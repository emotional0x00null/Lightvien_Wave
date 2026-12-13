/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef XHCI_H
#define XHCI_H
/*
 * kernel/xhci.h — xHCI (USB 3.x) host controller driver + USB HID boot mouse/keyboard
 * ============================================================================
 * WHY THIS EXISTS: a modern PC has no PS/2 port. Its USB mouse/keyboard hang off
 * an xHCI controller, and without a driver the pointer simply never moves
 * (firmware "legacy USB emulation" is normally off when booting via UEFI).
 *
 * WHAT IT DOES
 *   1. finds the xHCI controller on PCI, enables memory space + bus mastering,
 *      maps its registers (uncached, also when the BAR is above 4 GiB),
 *   2. takes ownership from the BIOS/UEFI (USB Legacy Support capability) and,
 *      on old Intel chipsets, routes the shared ports to xHCI,
 *   3. resets the controller and sets up DCBAA, scratchpad, command ring and
 *      event ring,
 *   4. enumerates every root-hub port with a device: port reset, Enable Slot,
 *      Address Device, device + configuration descriptors,
 *   5. configures HID *boot protocol* interfaces (mouse = protocol 2, keyboard =
 *      protocol 1) and keeps one interrupt-IN transfer queued per interface,
 *   6. translates reports: mouse -> Mouse::FeedUsb(), keyboard -> PS/2 set-1
 *      scan codes pushed into the same ring buffer the PS/2 IRQ1 handler uses
 *      (so the rest of the OS does not care where a key came from).
 *
 * It is POLLED from the GUI loop (xhci_poll()); no interrupts are required, and
 * ports are re-scanned a few times a second, so hot-plug works.
 *
 * LIMITS (honest list): root-hub ports only (a device behind an external USB hub
 * is not enumerated), boot-protocol HID only (no absolute-position tablets /
 * touchscreens, no media keys), no USB mass storage, one xHCI controller.
 * A one-line status is kept in g_usb_status[] and shown in System Information,
 * so problems can be diagnosed on real hardware without a serial cable.
 */
#include <stdint.h>
#include "pci.h"
#include "pm/page_alloc.h"
#include "../drivers/mouse/mouse.h"

extern char g_usb_status[96];
extern uint32_t* vram;

/* ───────────────────────── tiny utilities ───────────────────────── */
static inline uint32_t xh_ms(){ return (uint32_t)g_irq_ticks*5u; }   /* 200 Hz tick */
static void xh_delay(uint32_t ms){
    uint32_t t0=xh_ms(), spins=0;
    while((uint32_t)(xh_ms()-t0)<ms){
        __asm__ volatile("pause");
        if(++spins>200000000u) break;        /* timer not running: never hang */
    }
}
static void xh_set_status(const char* s){
    int i=0; while(s[i]&&i<95){ g_usb_status[i]=s[i]; i++; } g_usb_status[i]=0;
}
static void xh_log(const char* s){ serial_puts(COM1,"xhci: "); serial_puts(COM1,s); serial_puts(COM1,"\n"); }
static void xh_log_hex(const char* s,uint32_t v){
    serial_puts(COM1,"xhci: "); serial_puts(COM1,s); serial_hex(COM1,v); serial_puts(COM1,"\n");
}

/* ───────────────────────── MMIO ───────────────────────── */
static volatile uint8_t *xh_cap=0,*xh_op=0,*xh_rt=0,*xh_db=0;
static inline uint32_t xh_r32(volatile uint8_t* b,uint32_t o){ return *(volatile uint32_t*)(b+o); }
static inline void     xh_w32(volatile uint8_t* b,uint32_t o,uint32_t v){ *(volatile uint32_t*)(b+o)=v; }
static inline void     xh_w64(volatile uint8_t* b,uint32_t o,uint64_t v){ xh_w32(b,o,(uint32_t)v); xh_w32(b,o+4,(uint32_t)(v>>32)); }
/* DMA structures (rings, ERST, DCBAA) are plain memory; the controller reads them as soon as
 * its address is written to an MMIO register. Without a barrier the compiler is free to move
 * the stores that fill them to AFTER that register write (a latent bug that worked or failed
 * depending on code generation). Call this between "fill the structure" and "tell the device". */
static inline void xh_dma_fence(){ __asm__ volatile("":::"memory"); __sync_synchronize(); }

#define XH_USBCMD   0x00
#define XH_USBSTS   0x04
#define XH_CRCR     0x18
#define XH_DCBAAP   0x30
#define XH_CONFIG   0x38
#define XH_PORTSC(n) (0x400u+0x10u*((n)-1))
#define XH_PORT_RW1C 0x00FE0002u   /* PED + change bits: writing 1 clears/disables */

static uint32_t xh_ctxsz=32;      /* 32 or 64 bytes per context (HCCPARAMS1.CSZ) */
static uint32_t xh_maxports=0, xh_maxslots=0;
static bool     xh_ready=false;

/* ───────────────────────── DMA memory (static, identity mapped, < 4 GiB) ───────────────────────── */
struct XhTrb { uint32_t p0,p1,status,control; };   /* accessed with explicit barriers / volatile reads */
#define XH_RING_TRBS 256
#define XH_MAXDEV    8

struct XhRing { XhTrb* trbs; uint32_t enq; uint32_t cycle; };

alignas(4096) static uint8_t  g_xh_dcbaa[4096];
alignas(4096) static XhTrb    g_xh_cmd[XH_RING_TRBS];
alignas(4096) static XhTrb    g_xh_evt[XH_RING_TRBS];
alignas(64)   static uint32_t g_xh_erst[8];
/* per device: [0]=output ctx [1]=input ctx [2]=ep0 ring [3]=hid0 ring [4]=hid1 ring [5]=buffers */
alignas(4096) static uint8_t  g_xh_devmem[XH_MAXDEV][6][4096];

static XhRing   g_xh_cmdring;
static uint32_t g_xh_evt_idx=0, g_xh_evt_ccs=1;

struct XhHid {
    bool     active;
    uint8_t  proto;            /* 1 keyboard, 2 mouse */
    uint8_t  iface, dci, maxpkt, interval, epaddr;
    XhRing   ring;
    uint8_t* buf;              /* report buffer */
    uint8_t  prev[8];          /* keyboard: previous report */
};
struct XhDev {
    bool     used;
    uint8_t  slot, port, speed;
    XhRing   ep0;
    XhHid    hid[2];
    uint8_t *devctx,*inctx,*dbuf;
    uint32_t dbuf_phys_unused;
};
static XhDev g_xh_dev[XH_MAXDEV];
static uint8_t g_xh_port_tries[64];

/* completion mailboxes filled by the event handler */
static struct { volatile bool done; uint32_t code, slot; } g_xh_cmdres;
static struct { volatile bool done; uint32_t code, slot, dci; } g_xh_xfer;
static Mouse* g_xh_mouse=0;
static bool   g_xh_dirty=false;       /* input arrived: caller should redraw */
static int    g_xh_n_mouse=0, g_xh_n_kbd=0;

/* ───────────────────────── rings ───────────────────────── */
static void xr_init(XhRing& r,XhTrb* base){
    for(int i=0;i<XH_RING_TRBS;i++){ base[i].p0=base[i].p1=base[i].status=base[i].control=0; }
    r.trbs=base; r.enq=0; r.cycle=1;
    uint64_t a=(uint64_t)(uintptr_t)base;
    XhTrb* l=&base[XH_RING_TRBS-1];
    l->p0=(uint32_t)a; l->p1=(uint32_t)(a>>32); l->status=0;
    l->control=(6u<<10)|(1u<<1);                       /* Link, Toggle Cycle */
}
static uint64_t xr_phys(XhRing& r,uint32_t idx){ return (uint64_t)(uintptr_t)&r.trbs[idx]; }
/* Queue one TRB; returns its physical address. */
static uint64_t xr_push(XhRing& r,uint32_t p0,uint32_t p1,uint32_t st,uint32_t ctrl){
    XhTrb* t=&r.trbs[r.enq];
    t->p0=p0; t->p1=p1; t->status=st;
    __sync_synchronize();
    t->control=ctrl|r.cycle;
    uint64_t addr=(uint64_t)(uintptr_t)t;
    r.enq++;
    if(r.enq==XH_RING_TRBS-1){                          /* hand over via the link TRB */
        XhTrb* l=&r.trbs[XH_RING_TRBS-1];
        __sync_synchronize();
        l->control=(6u<<10)|(1u<<1)|r.cycle;
        r.enq=0; r.cycle^=1u;
    }
    return addr;
}
static inline void xh_ring_db(uint32_t slot,uint32_t target){
    __sync_synchronize();
    xh_w32(xh_db,slot*4,target);
}

/* ───────────────────────── HID usage -> PS/2 set-1 scan code ───────────────────────── */
/* value: low byte = scan code, bit 8 = needs 0xE0 prefix. 0 = unmapped. */
static uint16_t xh_hid_to_sc(uint8_t u){
    static const uint8_t letters[26]={0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
                                      0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C};
    if(u>=0x04&&u<=0x1D) return letters[u-0x04];
    if(u>=0x1E&&u<=0x26) return (uint16_t)(0x02+(u-0x1E));          /* 1..9 */
    switch(u){
        case 0x27: return 0x0B;  case 0x28: return 0x1C;  case 0x29: return 0x01;  case 0x2A: return 0x0E;
        case 0x2B: return 0x0F;  case 0x2C: return 0x39;  case 0x2D: return 0x0C;  case 0x2E: return 0x0D;
        case 0x2F: return 0x1A;  case 0x30: return 0x1B;  case 0x31: return 0x2B;  case 0x32: return 0x2B;
        case 0x33: return 0x27;  case 0x34: return 0x28;  case 0x35: return 0x29;  case 0x36: return 0x33;
        case 0x37: return 0x34;  case 0x38: return 0x35;  case 0x39: return 0x3A;
        case 0x44: return 0x57;  case 0x45: return 0x58;  case 0x64: return 0x56;
        case 0x49: return 0x152; case 0x4A: return 0x147; case 0x4B: return 0x149; case 0x4C: return 0x153;
        case 0x4D: return 0x14F; case 0x4E: return 0x151; case 0x4F: return 0x14D; case 0x50: return 0x14B;
        case 0x51: return 0x150; case 0x52: return 0x148;
        case 0x54: return 0x135; case 0x55: return 0x37;  case 0x56: return 0x4A;  case 0x57: return 0x4E;
        case 0x58: return 0x11C; case 0x59: return 0x4F;  case 0x5A: return 0x50;  case 0x5B: return 0x51;
        case 0x5C: return 0x4B;  case 0x5D: return 0x4C;  case 0x5E: return 0x4D;  case 0x5F: return 0x47;
        case 0x60: return 0x48;  case 0x61: return 0x49;  case 0x62: return 0x52;  case 0x63: return 0x53;
    }
    if(u>=0x3A&&u<=0x43) return (uint16_t)(0x3B+(u-0x3A));          /* F1..F10 */
    return 0;
}
static void xh_push_sc(uint16_t sc,bool release){
    if(!sc) return;
    if(sc&0x100) kbd_ringbuf_push(0xE0);
    kbd_ringbuf_push((uint8_t)((sc&0xFF)|(release?0x80:0)));
    g_xh_dirty=true;
}
static uint8_t  g_xh_rep_key=0;
static uint32_t g_xh_rep_next=0;

static void xh_kbd_report(XhHid& h,const uint8_t* r){
    /* modifiers (byte 0): LCtrl LShift LAlt LGui RCtrl RShift RAlt RGui */
    static const uint16_t mod_sc[8]={0x1D,0x2A,0x38,0x15B,0x11D,0x36,0x138,0x15C};
    uint8_t pm=h.prev[0], nm=r[0];
    for(int b=0;b<8;b++){
        bool was=(pm>>b)&1, is=(nm>>b)&1;
        if(was!=is) xh_push_sc(mod_sc[b],!is);
    }
    for(int i=2;i<8;i++){                                           /* released keys */
        uint8_t k=h.prev[i]; if(k<4) continue;
        bool still=false; for(int j=2;j<8;j++) if(r[j]==k) still=true;
        if(!still){ xh_push_sc(xh_hid_to_sc(k),true); if(g_xh_rep_key==k) g_xh_rep_key=0; }
    }
    for(int i=2;i<8;i++){                                           /* newly pressed keys */
        uint8_t k=r[i]; if(k<4) continue;
        bool was=false; for(int j=2;j<8;j++) if(h.prev[j]==k) was=true;
        if(!was){ xh_push_sc(xh_hid_to_sc(k),false); g_xh_rep_key=k; g_xh_rep_next=xh_ms()+500; }
    }
    for(int i=0;i<8;i++) h.prev[i]=r[i];
}

/* ───────────────────────── events ───────────────────────── */
static XhDev* xh_dev_by_slot(uint32_t slot){
    for(int i=0;i<XH_MAXDEV;i++) if(g_xh_dev[i].used && g_xh_dev[i].slot==slot) return &g_xh_dev[i];
    return 0;
}
static void xh_queue_hid(XhDev& d,XhHid& h){
    uint64_t b=(uint64_t)(uintptr_t)h.buf;
    for(int i=0;i<8;i++) h.buf[i]=0;
    xr_push(h.ring,(uint32_t)b,(uint32_t)(b>>32),h.maxpkt>8?8:h.maxpkt,(1u<<10)|(1u<<5)|(1u<<2)); /* Normal, IOC, ISP */
    xh_ring_db(d.slot,h.dci);
}
static void xh_cmd_reset_ep_async(XhDev& d,uint32_t dci,XhRing& ring); /* fwd */

static void xh_hid_done(XhDev& d,XhHid& h,uint32_t code,uint32_t resid){
    if(code==1 || code==13){                                        /* success / short packet */
        uint32_t want=h.maxpkt>8?8:h.maxpkt;
        uint32_t got=want>resid?want-resid:0;
        if(h.proto==2 && got>=3 && g_xh_mouse){
            g_xh_mouse->FeedUsb(h.buf[0],(int8_t)h.buf[1],(int8_t)h.buf[2]);
            g_xh_dirty=true;
        } else if(h.proto==1 && got>=8){
            xh_kbd_report(h,h.buf);
        }
        xh_queue_hid(d,h);
    } else if(code==6){                                             /* stall: recover endpoint */
        xh_cmd_reset_ep_async(d,h.dci,h.ring);
        xh_queue_hid(d,h);
    } else if(code==4 || code==3 || code==9){                       /* transient bus errors */
        xh_queue_hid(d,h);
    }                                                               /* else: leave it stopped */
}

static void xh_handle_event(XhTrb* t){
    uint32_t type=(t->control>>10)&63u;
    if(type==33u){                                                  /* command completion */
        g_xh_cmdres.code=t->status>>24; g_xh_cmdres.slot=t->control>>24; g_xh_cmdres.done=true;
    } else if(type==32u){                                           /* transfer event */
        uint32_t slot=t->control>>24, dci=(t->control>>16)&31u, code=t->status>>24, resid=t->status&0xFFFFFFu;
        XhDev* d=xh_dev_by_slot(slot);
        if(d){
            for(int i=0;i<2;i++) if(d->hid[i].active && d->hid[i].dci==dci){ xh_hid_done(*d,d->hid[i],code,resid); return; }
        }
        g_xh_xfer.code=code; g_xh_xfer.slot=slot; g_xh_xfer.dci=dci; g_xh_xfer.done=true;
    }                                                               /* 34 = port change: ports are polled */
}
/* Drain the event ring. */
static void xh_events(){
    bool any=false;
    for(int n=0;n<64;n++){
        XhTrb* t=&g_xh_evt[g_xh_evt_idx];
        if((*(volatile uint32_t*)&t->control&1u)!=g_xh_evt_ccs) break;
        __sync_synchronize();
        XhTrb ev; ev.p0=t->p0; ev.p1=t->p1; ev.status=t->status; ev.control=t->control;
        /* Advance BEFORE handling: a handler may issue a command (e.g. Reset Endpoint)
         * which re-enters xh_events(); it must not see this event a second time. */
        g_xh_evt_idx++;
        if(g_xh_evt_idx==XH_RING_TRBS){ g_xh_evt_idx=0; g_xh_evt_ccs^=1u; }
        uint64_t p=(uint64_t)(uintptr_t)&g_xh_evt[g_xh_evt_idx];
        xh_w64(xh_rt,0x20+0x18,p|8u);                               /* ERDP, clear Event Handler Busy */
        xh_handle_event(&ev);
        any=true;
    }
    (void)any;
}

/* ───────────────────────── commands ───────────────────────── */
static bool xh_command(uint32_t p0,uint32_t p1,uint32_t ctrl,uint32_t* slot_out=0,uint32_t timeout_ms=500){
    g_xh_cmdres.done=false;
    xr_push(g_xh_cmdring,p0,p1,0,ctrl);
    xh_ring_db(0,0);
    uint32_t t0=xh_ms();
    while(!g_xh_cmdres.done){
        xh_events();
        if((uint32_t)(xh_ms()-t0)>timeout_ms){
            xh_log_hex("command timeout, type=",(ctrl>>10)&63u);
            xh_log_hex("   USBSTS=",xh_r32(xh_op,XH_USBSTS)); xh_log_hex("   USBCMD=",xh_r32(xh_op,XH_USBCMD));
            xh_log_hex("   CRCR lo=",xh_r32(xh_op,XH_CRCR)); xh_log_hex("   evt[idx].control=",g_xh_evt[g_xh_evt_idx].control);
            xh_log_hex("   evt[0].control=",g_xh_evt[0].control); xh_log_hex("   evt idx=",g_xh_evt_idx);
            xh_log_hex("   IMAN=",xh_r32(xh_rt,0x20)); xh_log_hex("   ERDP lo=",xh_r32(xh_rt,0x38));
            /* A controller that stops answering (or reports HCE) is given up on, so the GUI
             * loop is never stalled by repeated timeouts. */
            xh_ready=false;
            xh_set_status((xh_r32(xh_op,XH_USBSTS)&(1u<<12))?"USB: xHCI host controller error (driver stopped)":"USB: xHCI not responding (driver stopped)");
            return false; }
        __asm__ volatile("pause");
    }
    if(slot_out) *slot_out=g_xh_cmdres.slot;
    if(g_xh_cmdres.code!=1){ xh_log_hex("command failed, type=",(ctrl>>10)&63u); xh_log_hex("   completion code=",g_xh_cmdres.code); return false; }
    return true;
}
static void xh_cmd_reset_ep(XhDev& d,uint32_t dci,XhRing& ring){
    xh_command(0,0,(14u<<10)|(dci<<16)|((uint32_t)d.slot<<24));                        /* Reset Endpoint */
    uint64_t p=xr_phys(ring,ring.enq)|ring.cycle;
    xh_command((uint32_t)p,(uint32_t)(p>>32),(16u<<10)|(dci<<16)|((uint32_t)d.slot<<24)); /* Set TR Dequeue Ptr */
}
static void xh_cmd_reset_ep_async(XhDev& d,uint32_t dci,XhRing& ring){ xh_cmd_reset_ep(d,dci,ring); }

/* Control transfer on EP0. dir_in: data stage direction. Returns bytes' success. */
static bool xh_control(XhDev& d,uint8_t bm,uint8_t req,uint16_t val,uint16_t idx,uint16_t len,bool dir_in){
    uint64_t buf=(uint64_t)(uintptr_t)d.dbuf;
    uint32_t trt=len==0?0u:(dir_in?3u:2u);
    g_xh_xfer.done=false;
    xr_push(d.ep0,(uint32_t)bm|((uint32_t)req<<8)|((uint32_t)val<<16),(uint32_t)idx|((uint32_t)len<<16),8,
            (2u<<10)|(1u<<6)|(trt<<16));
    if(len) xr_push(d.ep0,(uint32_t)buf,(uint32_t)(buf>>32),len,(3u<<10)|((dir_in?1u:0u)<<16));
    xr_push(d.ep0,0,0,0,(4u<<10)|(1u<<5)|(((len==0)||!dir_in)?(1u<<16):0u));
    xh_ring_db(d.slot,1);
    uint32_t t0=xh_ms();
    while(!g_xh_xfer.done){
        xh_events();
        if((uint32_t)(xh_ms()-t0)>500){ xh_log("control transfer timeout"); return false; }
        __asm__ volatile("pause");
    }
    if(g_xh_xfer.code==1||g_xh_xfer.code==13) return true;
    xh_log_hex("control transfer error, code=",g_xh_xfer.code);
    if(g_xh_xfer.code==6) xh_cmd_reset_ep(d,1,d.ep0);
    return false;
}

/* ───────────────────────── contexts ───────────────────────── */
static inline uint32_t* xh_ctx(uint8_t* base,uint32_t index){ return (uint32_t*)(base+index*xh_ctxsz); }
static void xh_zero(uint8_t* p,uint32_t n){ for(uint32_t i=0;i<n;i++) p[i]=0; }
static uint32_t xh_log2(uint32_t v){ uint32_t n=0; while((1u<<(n+1))<=v) n++; return n; }

static void xh_free_dev(XhDev& d){
    if(!d.used) return;
    xh_command(0,0,(10u<<10)|((uint32_t)d.slot<<24));                               /* Disable Slot */
    ((uint32_t*)g_xh_dcbaa)[d.slot*2]=0; ((uint32_t*)g_xh_dcbaa)[d.slot*2+1]=0;
    for(int i=0;i<2;i++){
        if(d.hid[i].active){ if(d.hid[i].proto==2) g_xh_n_mouse--; else g_xh_n_kbd--; }
        d.hid[i].active=false;
    }
    if(g_xh_rep_key) g_xh_rep_key=0;
    d.used=false;
}

/* Bring up the device on `port` (1-based). Returns true if at least one HID interface is live. */
static bool xh_enumerate(uint32_t port){
    uint32_t psc=xh_r32(xh_op,XH_PORTSC(port));
    if(!(psc&1u)) return false;
    if(!(psc&(1u<<9))){ xh_w32(xh_op,XH_PORTSC(port),(psc&~XH_PORT_RW1C)|(1u<<9)); xh_delay(20); }  /* port power */

    /* reset the port */
    psc=xh_r32(xh_op,XH_PORTSC(port));
    xh_w32(xh_op,XH_PORTSC(port),(psc&~XH_PORT_RW1C)|(1u<<4));                      /* PR */
    uint32_t t0=xh_ms();
    while(!(xh_r32(xh_op,XH_PORTSC(port))&(1u<<21))){                              /* wait PRC */
        if((uint32_t)(xh_ms()-t0)>600){ xh_log_hex("port reset timeout, port=",port); return false; }
        __asm__ volatile("pause");
    }
    psc=xh_r32(xh_op,XH_PORTSC(port));
    xh_w32(xh_op,XH_PORTSC(port),(psc&~XH_PORT_RW1C)|(1u<<21)|(1u<<17));            /* ack PRC + CSC */
    xh_delay(20);
    psc=xh_r32(xh_op,XH_PORTSC(port));
    if(!(psc&1u) || !(psc&2u)){ xh_log_hex("port not enabled after reset, portsc=",psc); return false; }
    uint32_t speed=(psc>>10)&15u;                                                   /* 1 FS, 2 LS, 3 HS, 4 SS */

    /* free device slot in our table */
    XhDev* dp=0;
    for(int i=0;i<XH_MAXDEV;i++) if(!g_xh_dev[i].used){ dp=&g_xh_dev[i]; break; }
    if(!dp){ xh_log("device table full"); return false; }
    int di=(int)(dp-g_xh_dev);
    XhDev& d=*dp;
    uint32_t slot=0;
    if(!xh_command(0,0,(9u<<10),&slot) || slot==0 || slot>XH_MAXDEV){ xh_log("Enable Slot failed"); return false; }

    d.used=true; d.slot=(uint8_t)slot; d.port=(uint8_t)port; d.speed=(uint8_t)speed;
    d.devctx=g_xh_devmem[di][0]; d.inctx=g_xh_devmem[di][1]; d.dbuf=g_xh_devmem[di][5];
    for(int i=0;i<2;i++){ d.hid[i].active=false; d.hid[i].buf=g_xh_devmem[di][5]+1024+i*64; }
    xh_zero(d.devctx,4096); xh_zero(d.inctx,4096);
    xr_init(d.ep0,(XhTrb*)g_xh_devmem[di][2]);
    uint64_t dctx=(uint64_t)(uintptr_t)d.devctx;
    ((uint32_t*)g_xh_dcbaa)[slot*2]=(uint32_t)dctx; ((uint32_t*)g_xh_dcbaa)[slot*2+1]=(uint32_t)(dctx>>32);

    uint32_t mps = speed==4?512u : speed==3?64u : 8u;                               /* LS/FS start at 8, fixed below */
    uint32_t* ic=xh_ctx(d.inctx,0); ic[0]=0; ic[1]=3u;                              /* add slot + EP0 */
    uint32_t* sc=xh_ctx(d.inctx,1); sc[0]=(speed<<20)|(1u<<27); sc[1]=(port<<16);
    uint32_t* e0=xh_ctx(d.inctx,2);
    e0[1]=(3u<<1)|(4u<<3)|(mps<<16);
    uint64_t r0=xr_phys(d.ep0,0)|1u; e0[2]=(uint32_t)r0; e0[3]=(uint32_t)(r0>>32); e0[4]=8;
    uint64_t ictx=(uint64_t)(uintptr_t)d.inctx;
    bool ok=xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(11u<<10)|(slot<<24));    /* Address Device */
    if(!ok){ xh_free_dev(d); return false; }
    xh_delay(10);

    /* device descriptor (first 8 bytes tell us EP0's real max packet size) */
    if(!xh_control(d,0x80,6,0x0100,0,8,true)){ xh_free_dev(d); return false; }
    uint32_t real_mps=d.dbuf[7];
    {
        if((speed==1||speed==2) && real_mps!=0 && real_mps!=mps){                   /* LS/FS: fix EP0 packet size */
            uint32_t* oe=xh_ctx(d.devctx,1);              /* output ctx: [0]=slot [1]=EP0 */
            xh_zero(d.inctx,4096);
            ic=xh_ctx(d.inctx,0); ic[1]=2u;
            uint32_t* ne=xh_ctx(d.inctx,2);
            for(uint32_t k=0;k<5;k++) ne[k]=oe[k];
            ne[1]=(ne[1]&0xFFFFu)|(real_mps<<16);
            xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(13u<<10)|(slot<<24));    /* Evaluate Context */
        }
    }
    if(!xh_control(d,0x80,6,0x0100,0,18,true)){ xh_free_dev(d); return false; }
    uint16_t vid=(uint16_t)(d.dbuf[8]|(d.dbuf[9]<<8)), pid=(uint16_t)(d.dbuf[10]|(d.dbuf[11]<<8));
    uint8_t  dclass=d.dbuf[4];
    serial_puts(COM1,"xhci: device on port "); serial_hex(COM1,port); serial_puts(COM1," vid=");
    serial_hex(COM1,vid); serial_puts(COM1," pid="); serial_hex(COM1,pid);
    serial_puts(COM1," speed="); serial_hex(COM1,speed); serial_puts(COM1,"\n");
    if(dclass==9){ xh_log("USB hub: not supported yet (devices behind hubs are not enumerated)"); xh_free_dev(d); return false; }

    /* configuration descriptor */
    if(!xh_control(d,0x80,6,0x0200,0,9,true)){ xh_free_dev(d); return false; }
    uint32_t total=d.dbuf[2]|(d.dbuf[3]<<8); if(total>255) total=255; if(total<9) total=9;
    uint8_t cfgval=d.dbuf[5];
    if(!xh_control(d,0x80,6,0x0200,0,(uint16_t)total,true)){ xh_free_dev(d); return false; }

    int nh=0; bool want=false; uint8_t cur_if=0,cur_proto=0;
    for(uint32_t p=0;p+2<=total && d.dbuf[p]>=2;p+=d.dbuf[p]){
        uint8_t len=d.dbuf[p], type=d.dbuf[p+1];
        if(type==4 && len>=9){
            cur_if=d.dbuf[p+2];
            want=(d.dbuf[p+3]==0 && d.dbuf[p+5]==3 && d.dbuf[p+6]==1 && (d.dbuf[p+7]==1||d.dbuf[p+7]==2));
            cur_proto=d.dbuf[p+7];
        } else if(type==5 && len>=7 && want && nh<2){
            uint8_t addr=d.dbuf[p+2], attr=d.dbuf[p+3];
            if((attr&3)==3 && (addr&0x80)){
                XhHid& h=d.hid[nh++];
                h.active=false; h.proto=cur_proto; h.iface=cur_if; h.epaddr=addr;
                h.dci=(uint8_t)(((addr&15)*2)+1);
                h.maxpkt=(uint8_t)(d.dbuf[p+4]>64?64:d.dbuf[p+4]);
                h.interval=d.dbuf[p+6]; want=false;
                for(int k=0;k<8;k++) h.prev[k]=0;
            }
        }
    }
    if(nh==0){ xh_log("no HID boot mouse/keyboard interface on this device"); xh_free_dev(d); return false; }

    if(!xh_control(d,0x00,9,cfgval,0,0,false)){ xh_free_dev(d); return false; }    /* SET_CONFIGURATION */
    for(int i=0;i<nh;i++)                                                         /* SET_PROTOCOL(boot); ignore stalls */
        xh_control(d,0x21,0x0B,0,d.hid[i].iface,0,false);

    /* Configure Endpoint */
    uint32_t maxdci=1; for(int i=0;i<nh;i++) if(d.hid[i].dci>maxdci) maxdci=d.hid[i].dci;
    { uint32_t* os=xh_ctx(d.devctx,0); uint32_t* ns; xh_zero(d.inctx,4096);
      ic=xh_ctx(d.inctx,0); ic[0]=0; ic[1]=1u;
      ns=xh_ctx(d.inctx,1); for(uint32_t k=0;k<8;k++) ns[k]=os[k];
      ns[0]=(ns[0]&0x07FFFFFFu)|(maxdci<<27);
      for(int i=0;i<nh;i++){
          XhHid& h=d.hid[i];
          ic[1]|=(1u<<h.dci);
          xr_init(h.ring,(XhTrb*)g_xh_devmem[di][3+i]);
          uint32_t iv;
          if(speed>=3){ iv=h.interval>0?h.interval-1u:0u; if(iv>15) iv=15; }
          else { iv=xh_log2((uint32_t)(h.interval?h.interval:8)*8u); if(iv<3) iv=3; if(iv>10) iv=10; }
          uint32_t* ep=xh_ctx(d.inctx,1+h.dci);
          ep[0]=(iv<<16);
          ep[1]=(3u<<1)|(7u<<3)|((uint32_t)h.maxpkt<<16);                       /* CErr=3, Interrupt IN */
          uint64_t rp=xr_phys(h.ring,0)|1u; ep[2]=(uint32_t)rp; ep[3]=(uint32_t)(rp>>32);
          ep[4]=8u|((uint32_t)h.maxpkt<<16);
      } }
    if(!xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(12u<<10)|(slot<<24))){ xh_free_dev(d); return false; }

    for(int i=0;i<nh;i++){
        d.hid[i].active=true;
        if(d.hid[i].proto==2) g_xh_n_mouse++; else g_xh_n_kbd++;
        xh_queue_hid(d,d.hid[i]);
    }
    xh_log(nh==2?"HID mouse+keyboard ready":(d.hid[0].proto==2?"HID mouse ready":"HID keyboard ready"));
    return true;
}

/* ───────────────────────── status text ───────────────────────── */
static void xh_update_status(){
    char s[96]; int n=0;
    const char* a="xHCI ports="; while(*a) s[n++]=*a++;
    n+= 0; { uint32_t v=xh_maxports; char t[4]; int k=0; do{ t[k++]=(char)('0'+v%10); v/=10; }while(v); while(k) s[n++]=t[--k]; }
    const char* b=" mouse="; while(*b) s[n++]=*b++; s[n++]=(char)('0'+g_xh_n_mouse);
    const char* c=" kbd=";   while(*c) s[n++]=*c++; s[n++]=(char)('0'+g_xh_n_kbd);
    s[n]=0; xh_set_status(s);
}

/* ───────────────────────── hot-plug scan ───────────────────────── */
static uint32_t g_xh_next_scan=0;
static void xh_scan_ports(){
    for(uint32_t p=1;p<=xh_maxports && p<64 && xh_ready;p++){
        uint32_t psc=xh_r32(xh_op,XH_PORTSC(p));
        if(psc&(0x7Fu<<17)) xh_w32(xh_op,XH_PORTSC(p),(psc&~XH_PORT_RW1C)|(psc&(0x7Fu<<17))); /* ack changes */
        bool present=psc&1u;
        XhDev* dev=0; for(int i=0;i<XH_MAXDEV;i++) if(g_xh_dev[i].used && g_xh_dev[i].port==p) dev=&g_xh_dev[i];
        if(dev && !present){ xh_log_hex("device removed from port ",p); xh_free_dev(*dev); xh_update_status(); }
        else if(!dev && present){
            if(g_xh_port_tries[p]<6){
                g_xh_port_tries[p]++;
                if(xh_enumerate(p)) { g_xh_port_tries[p]=0; }
                xh_update_status();
            }
        } else if(!present) g_xh_port_tries[p]=0;
    }
}

/* ───────────────────────── init ───────────────────────── */
static bool xh_wait(uint32_t off,uint32_t mask,uint32_t want,uint32_t ms){
    uint32_t t0=xh_ms();
    while((xh_r32(xh_op,off)&mask)!=want){
        if((uint32_t)(xh_ms()-t0)>ms) return false;
        __asm__ volatile("pause");
    }
    return true;
}

/* Make the BAR region uncached (or map it if it is above the identity-mapped 4 GiB). */
static void xh_map_mmio(uint64_t phys,uint32_t len){
    uint64_t kcr3; __asm__ volatile("mov %%cr3,%0":"=r"(kcr3));
    uint64_t* pml4=(uint64_t*)(uintptr_t)(kcr3&0x000FFFFFFFFFF000ULL);
    uint64_t* pdpt=(uint64_t*)(uintptr_t)(pml4[0]&0x000FFFFFFFFFF000ULL);
    uint64_t first=phys>>21, last=(phys+len-1)>>21;
    for(uint64_t m=first;m<=last;m++){
        uint64_t addr=m<<21; uint32_t pi=(uint32_t)(addr>>30), pd_i=(uint32_t)((addr>>21)&511);
        if(pi>=512) continue;
        if(!(pdpt[pi]&1u)){                                                         /* above 4 GiB: new page directory */
            uint64_t f=page_alloc_frame(); if(!f) continue;
            uint64_t* z=(uint64_t*)(uintptr_t)f; for(int i=0;i<512;i++) z[i]=0;
            pdpt[pi]=f|3u;
        }
        uint64_t* pd=(uint64_t*)(uintptr_t)(pdpt[pi]&0x000FFFFFFFFFF000ULL);
        bool overlaps_fb=vram && (((uint64_t)(uintptr_t)vram>>21)==m);
        if(overlaps_fb) continue;                                                   /* never make the framebuffer UC */
        pd[pd_i]=(addr&~0x1FFFFFULL)|0x83u|0x18u;                                    /* 2 MiB, present, rw, PWT|PCD */
    }
    __asm__ volatile("mov %0,%%cr3"::"r"(kcr3):"memory");                           /* flush TLB */
}

static bool xhci_init(Mouse* mouse){
    g_xh_mouse=mouse;
    xh_set_status("USB: no xHCI controller found");
    static PciUsbController found[8];
    int n=pci_scan_usb_controllers(found,8);
    int idx=-1; for(int i=0;i<n;i++) if(found[i].type==USB_CTRL_XHCI){ idx=i; break; }
    if(idx<0){ xh_log("no xHCI controller on PCI"); return false; }
    PciUsbController& c=found[idx];

    uint32_t bar0=pci_cfg_read32(c.bus,c.dev,c.fn,0x10);
    uint64_t base=bar0&~0xFULL;
    if(((bar0>>1)&3u)==2u) base|=((uint64_t)pci_cfg_read32(c.bus,c.dev,c.fn,0x14))<<32;
    if(base==0){ xh_set_status("USB: xHCI BAR not assigned by firmware"); xh_log("BAR0 is 0"); return false; }
    xh_log_hex("controller vendor=",c.vendor_id); xh_log_hex("   device=",c.device_id);
    xh_log_hex("   BAR0 low=",(uint32_t)base); xh_log_hex("   BAR0 high=",(uint32_t)(base>>32));

    uint32_t cmd=pci_cfg_read32(c.bus,c.dev,c.fn,0x04);
    pci_cfg_write32(c.bus,c.dev,c.fn,0x04,(cmd&0xFFFFu)|0x6u);                      /* memory space + bus master */

    /* old Intel chipsets (Panther/Lynx Point...) keep USB2 ports on EHCI until told otherwise */
    if(c.vendor_id==0x8086){
        uint16_t id=c.device_id;
        if(id==0x1E31||id==0x8C31||id==0x9C31||id==0x9CB1||id==0x22B5||id==0x8CB1){
            pci_cfg_write32(c.bus,c.dev,c.fn,0xD8,pci_cfg_read32(c.bus,c.dev,c.fn,0xDC));
            pci_cfg_write32(c.bus,c.dev,c.fn,0xD0,pci_cfg_read32(c.bus,c.dev,c.fn,0xD4));
            xh_log("Intel port routing switched to xHCI");
        }
    }

    xh_map_mmio(base,0x10000);
    xh_cap=(volatile uint8_t*)(uintptr_t)base;
    uint32_t caplen=xh_cap[0];
    uint32_t hcs1=xh_r32(xh_cap,4), hcs2=xh_r32(xh_cap,8), hcc1=xh_r32(xh_cap,0x10);
    xh_op=xh_cap+caplen; xh_rt=xh_cap+(xh_r32(xh_cap,0x18)&~0x1Fu); xh_db=xh_cap+(xh_r32(xh_cap,0x14)&~3u);
    xh_maxslots=hcs1&0xFF; xh_maxports=(hcs1>>24)&0xFF;
    xh_ctxsz=(hcc1&(1u<<2))?64u:32u;
    xh_log_hex("version=",xh_r32(xh_cap,0)>>16); xh_log_hex("maxports=",xh_maxports); xh_log_hex("maxslots=",xh_maxslots);
    if(xh_r32(xh_cap,0)==0xFFFFFFFFu){ xh_set_status("USB: xHCI registers unreadable"); xh_log("MMIO reads 0xFFFFFFFF"); return false; }

    /* BIOS/UEFI -> OS ownership handoff (USB Legacy Support capability, id 1) */
    for(uint32_t off=((hcc1>>16)&0xFFFFu)*4u, guard=0; off && guard<64; guard++){
        uint32_t v=xh_r32(xh_cap,off);
        if((v&0xFF)==1){
            if(v&(1u<<16)){                                                         /* BIOS owns it */
                xh_w32(xh_cap,off,v|(1u<<24));
                uint32_t t0=xh_ms();
                while((xh_r32(xh_cap,off)&(1u<<16)) && (uint32_t)(xh_ms()-t0)<1500) __asm__ volatile("pause");
                xh_log((xh_r32(xh_cap,off)&(1u<<16))?"BIOS did not release xHCI (continuing)":"took xHCI ownership from BIOS");
            }
            uint32_t ctl=xh_r32(xh_cap,off+4);
            ctl&=~((3u<<1)|(0xFFu<<5)|(7u<<17)); ctl|=0xE0000000u;                  /* SMIs off, ack status */
            xh_w32(xh_cap,off+4,ctl);
        }
        uint32_t next=(v>>8)&0xFF; if(!next) break; off+=next*4u;
    }

    /* reset */
    if(!(xh_r32(xh_op,XH_USBSTS)&1u)){
        xh_w32(xh_op,XH_USBCMD,xh_r32(xh_op,XH_USBCMD)&~1u);
        xh_wait(XH_USBSTS,1u,1u,200);
    }
    xh_w32(xh_op,XH_USBCMD,xh_r32(xh_op,XH_USBCMD)|2u);                             /* HCRST */
    if(!xh_wait(XH_USBCMD,2u,0,1500) || !xh_wait(XH_USBSTS,1u<<11,0,1500)){
        xh_set_status("USB: xHCI reset timed out"); xh_log("reset timeout"); return false;
    }

    uint32_t slots=xh_maxslots<XH_MAXDEV?xh_maxslots:XH_MAXDEV;
    xh_w32(xh_op,XH_CONFIG,slots);

    /* scratchpad buffers */
    uint32_t nscr=(((hcs2>>21)&0x1Fu)<<5)|((hcs2>>27)&0x1Fu);
    for(int i=0;i<4096;i++) g_xh_dcbaa[i]=0;
    if(nscr){
        if(nscr>512){ xh_set_status("USB: unsupported scratchpad size"); return false; }
        uint64_t arr=page_alloc_frame();
        if(!arr||arr>=0x100000000ULL){ xh_set_status("USB: no DMA memory"); return false; }
        uint64_t* a=(uint64_t*)(uintptr_t)arr; for(int i=0;i<512;i++) a[i]=0;
        for(uint32_t i=0;i<nscr;i++){
            uint64_t pg=page_alloc_frame();
            if(!pg||pg>=0x100000000ULL){ xh_set_status("USB: no DMA memory"); return false; }
            uint8_t* z=(uint8_t*)(uintptr_t)pg; for(int k=0;k<4096;k++) z[k]=0;
            a[i]=pg;
        }
        ((uint32_t*)g_xh_dcbaa)[0]=(uint32_t)arr; ((uint32_t*)g_xh_dcbaa)[1]=(uint32_t)(arr>>32);
        xh_log_hex("scratchpad buffers=",nscr);
    }
    xh_dma_fence();
    xh_w64(xh_op,XH_DCBAAP,(uint64_t)(uintptr_t)g_xh_dcbaa);

    /* command ring */
    xr_init(g_xh_cmdring,g_xh_cmd);
    xh_dma_fence();
    xh_w64(xh_op,XH_CRCR,((uint64_t)(uintptr_t)g_xh_cmd)|1u);

    /* event ring: one segment of 256 TRBs */
    for(int i=0;i<XH_RING_TRBS;i++){ g_xh_evt[i].p0=g_xh_evt[i].p1=g_xh_evt[i].status=g_xh_evt[i].control=0; }
    g_xh_evt_idx=0; g_xh_evt_ccs=1;
    uint64_t eb=(uint64_t)(uintptr_t)g_xh_evt;
    g_xh_erst[0]=(uint32_t)eb; g_xh_erst[1]=(uint32_t)(eb>>32); g_xh_erst[2]=XH_RING_TRBS; g_xh_erst[3]=0;
    xh_dma_fence();                                                                 /* ring + ERST contents must be visible before the device sees ERSTBA */
    xh_w32(xh_rt,0x20+0x00,1u);                                                     /* IMAN: clear IP, IE stays 0 (polling) */
    xh_w32(xh_rt,0x20+0x08,1u);                                                     /* ERSTSZ */
    xh_w64(xh_rt,0x20+0x18,eb);                                                     /* ERDP */
    xh_w64(xh_rt,0x20+0x10,(uint64_t)(uintptr_t)g_xh_erst);                         /* ERSTBA (arms the ring) */

    xh_dma_fence();
    xh_w32(xh_op,XH_USBCMD,xh_r32(xh_op,XH_USBCMD)|1u);                             /* run */
    if(!xh_wait(XH_USBSTS,1u,0,500)){ xh_set_status("USB: xHCI would not start"); xh_log("controller did not start"); return false; }
    xh_ready=true;
    xh_log("controller running");

    /* power every port, then give devices a moment and look */
    for(uint32_t p=1;p<=xh_maxports;p++){
        uint32_t psc=xh_r32(xh_op,XH_PORTSC(p));
        if(!(psc&(1u<<9))) xh_w32(xh_op,XH_PORTSC(p),(psc&~XH_PORT_RW1C)|(1u<<9));
    }
    xh_delay(120);
    xh_scan_ports();
    xh_update_status();
    xh_log(g_usb_status);
    return true;
}

/* Call from the GUI loop. Returns true when input arrived (caller should redraw). */
static bool xhci_poll(){
    if(!xh_ready) return false;
    if(xh_r32(xh_op,XH_USBSTS)&(1u<<12)){ xh_ready=false; xh_set_status("USB: xHCI host controller error (driver stopped)"); return false; }
    xh_events();
    uint32_t now=xh_ms();
    if(g_xh_rep_key && (int32_t)(now-g_xh_rep_next)>=0){                            /* typematic repeat */
        xh_push_sc(xh_hid_to_sc(g_xh_rep_key),false);
        g_xh_rep_next=now+33;
    }
    if((int32_t)(now-g_xh_next_scan)>=0){ g_xh_next_scan=now+400; xh_scan_ports(); }
    bool d=g_xh_dirty; g_xh_dirty=false; return d;
}

#endif
