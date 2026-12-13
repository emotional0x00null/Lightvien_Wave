/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef XHCI_H
#define XHCI_H
/*
 * kernel/usb/xhci.h — xHCI (USB 3.x) host controller driver + USB core (enumeration, hubs)
 * ============================================================================
 * The USB stack is split in three layers, all header-only and in this folder:
 *
 *   hid_parser.h   HID report-descriptor parser + report decoders (no kernel dependencies,
 *                  unit-tested on a normal PC)
 *   xhci.h         (this file) host controller driver and USB core: PCI discovery, BIOS handoff,
 *                  reset, rings, slots/contexts, device enumeration incl. USB HUBS, hot-plug
 *   usb_hid.h      class driver: boot keyboard/mouse, report-protocol mice, absolute pointers
 *                  (USB tablets / VM mouse), N-key-rollover keyboards, volume/mute keys
 *
 * WHY: a modern PC has no PS/2 port. Its USB mouse/keyboard hang off an xHCI controller, and
 * without a driver the pointer never moves (firmware "legacy USB emulation" is normally off
 * when booting via UEFI).
 *
 * ENUMERATION: root ports are reset and addressed; if the device is a HUB (class 9) it is
 * configured, its ports are powered and polled, and every device behind it is enumerated with
 * the xHCI route string, root-port number and (for low/full-speed devices behind a high-speed
 * hub) the Transaction Translator fields. Devices that no class driver claims stay enumerated
 * so `lsusb` can show them ("no driver").
 *
 * It is POLLED from the GUI loop (xhci_poll()); no interrupts are required, and ports and hubs
 * are re-scanned a few times a second, so hot-plug works.
 *
 * LIMITS (honest list): HID only (no mass storage, audio, ...), no isochronous endpoints, one
 * xHCI controller, SuperSpeed hubs are implemented but untested (QEMU has none), touchscreens /
 * digitizers are not decoded. A one-line status is kept in g_usb_status[] (System Information)
 * and `lsusb` in the Terminal lists every device, so real-hardware problems can be diagnosed
 * without a serial cable.
 */
#include <stdint.h>
#include "../pci.h"
#include "../pm/page_alloc.h"
#include "../../drivers/mouse/mouse.h"
#include "hid_parser.h"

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
#define XH_MAXDEV    16
#define XH_MAXHID    4

struct XhRing { XhTrb* trbs; uint32_t enq; uint32_t cycle; };

alignas(4096) static uint8_t  g_xh_dcbaa[4096];
alignas(4096) static XhTrb    g_xh_cmd[XH_RING_TRBS];
alignas(4096) static XhTrb    g_xh_evt[XH_RING_TRBS];
alignas(64)   static uint32_t g_xh_erst[8];
/* per device: [0]=output ctx [1]=input ctx [2]=ep0 ring [3..6]=HID rings [7]=buffers
 * (control-transfer data in 0..1023, one 64-byte report buffer per HID interface after that) */
alignas(4096) static uint8_t  g_xh_devmem[XH_MAXDEV][8][4096];

static XhRing   g_xh_cmdring;
static uint32_t g_xh_evt_idx=0, g_xh_evt_ccs=1;

enum { HID_MODE_BOOT_KBD=0, HID_MODE_BOOT_MOUSE=1, HID_MODE_REPORT=2 };
struct XhHid {                         /* one bound HID interface */
    bool     bound, active;
    bool     is_ptr, is_kbd, is_cons, is_abs;
    uint8_t  mode, iface, dci, epaddr, maxpkt, interval;
    XhRing   ring;
    uint8_t* buf;                      /* report buffer */
    HidProfile prof;                   /* HID_MODE_REPORT only */
    uint8_t  prev_mods; uint8_t prev_keys[24]; int prev_n;   /* keyboard state */
    uint16_t prev_cons[12]; int prev_ncons;                   /* consumer-key state */
};
struct XhDev {
    bool     used;
    uint8_t  slot, speed, root_port, depth, parent_port;
    int      parent;                   /* index of the hub this hangs off, -1 = root port */
    uint32_t route;                    /* xHCI route string: 4 bits per hub tier */
    uint8_t  tt_slot, tt_port;         /* Transaction Translator for LS/FS devices behind a HS hub */
    XhRing   ep0;
    uint8_t *devctx,*inctx,*dbuf;
    uint16_t vid,pid; uint8_t dclass;
    char     path[16];                 /* "3" = root port 3, "3.2" = port 2 of the hub on root port 3 */
    bool     is_hub; uint8_t nports; int child[16]; uint8_t tries[16];
    int      nhid; XhHid hid[XH_MAXHID];
};
static XhDev g_xh_dev[XH_MAXDEV];
static uint8_t g_xh_port_tries[64];

/* completion mailboxes filled by the event handler */
static struct { volatile bool done; uint32_t code, slot; } g_xh_cmdres;
static struct { volatile bool done; uint32_t code, slot, dci; } g_xh_xfer;
static Mouse* g_xh_mouse=0;
static bool   g_xh_dirty=false;       /* input arrived: caller should redraw */
static int    g_xh_n_mouse=0, g_xh_n_kbd=0, g_xh_n_hub=0;
static uint8_t  g_xh_rep_key=0;        /* key being held (typematic repeat), see usb_hid.h */
static uint32_t g_xh_rep_next=0;
static void (*g_usb_media_hook)(uint16_t usage)=0;   /* volume / mute keys: set by the shell */

/* implemented by the class driver (usb_hid.h) */
static int  usb_hid_probe(XhDev& d,const uint8_t* cfg,uint32_t total);
static void xh_hid_done(XhDev& d,XhHid& h,uint32_t code,uint32_t resid);
static void xh_hid_queue(XhDev& d,XhHid& h);
static void usb_hid_tick(uint32_t now);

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

/* ───────────────────────── events ───────────────────────── */
static XhDev* xh_dev_by_slot(uint32_t slot){
    for(int i=0;i<XH_MAXDEV;i++) if(g_xh_dev[i].used && g_xh_dev[i].slot==slot) return &g_xh_dev[i];
    return 0;
}
static void xh_handle_event(XhTrb* t){
    uint32_t type=(t->control>>10)&63u;
    if(type==33u){                                                  /* command completion */
        g_xh_cmdres.code=t->status>>24; g_xh_cmdres.slot=t->control>>24; g_xh_cmdres.done=true;
    } else if(type==32u){                                           /* transfer event */
        uint32_t slot=t->control>>24, dci=(t->control>>16)&31u, code=t->status>>24, resid=t->status&0xFFFFFFu;
        XhDev* d=xh_dev_by_slot(slot);
        if(d){
            for(int i=0;i<d->nhid;i++) if(d->hid[i].active && d->hid[i].dci==dci){ xh_hid_done(*d,d->hid[i],code,resid); return; }
        }
        g_xh_xfer.code=code; g_xh_xfer.slot=slot; g_xh_xfer.dci=dci; g_xh_xfer.done=true;
    }                                                               /* 34 = port change: ports are polled */
}
/* Drain the event ring. */
static void xh_events(){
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
    }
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

static void xh_update_status(){
    char s[96]; int n=0;
    auto cat=[&](const char* a){ while(*a&&n<92) s[n++]=*a++; };
    auto num=[&](uint32_t v){ char t[8]; int k=0; do{ t[k++]=(char)('0'+v%10); v/=10; }while(v&&k<7); while(k) s[n++]=t[--k]; };
    cat("xHCI ports="); num(xh_maxports);
    cat(" hubs=");  num((uint32_t)g_xh_n_hub);
    cat(" mouse="); num((uint32_t)g_xh_n_mouse);
    cat(" kbd=");   num((uint32_t)g_xh_n_kbd);
    s[n]=0; xh_set_status(s);
}
static void xh_hid_count(const XhHid& h,int delta){
    if(h.is_ptr) g_xh_n_mouse+=delta;
    if(h.is_kbd) g_xh_n_kbd+=delta;
}

static void xh_free_dev(XhDev& d){
    if(!d.used) return;
    xh_command(0,0,(10u<<10)|((uint32_t)d.slot<<24));                               /* Disable Slot */
    ((uint32_t*)g_xh_dcbaa)[d.slot*2]=0; ((uint32_t*)g_xh_dcbaa)[d.slot*2+1]=0;
    for(int i=0;i<d.nhid;i++){ if(d.hid[i].active) xh_hid_count(d.hid[i],-1); d.hid[i].active=false; }
    if(d.is_hub) g_xh_n_hub--;
    g_xh_rep_key=0;
    d.used=false;
}
/* A hub going away takes everything behind it along. */
static void xh_free_tree(int di){
    XhDev& d=g_xh_dev[di];
    if(!d.used) return;
    if(d.is_hub) for(int p=0;p<16;p++) if(d.child[p]>=0 && d.child[p]<XH_MAXDEV){ xh_free_tree(d.child[p]); d.child[p]=-1; }
    xh_free_dev(d);
}

static void xh_make_path(XhDev& d,int parent,uint32_t port){
    int n=0;
    if(parent>=0){ const char* pp=g_xh_dev[parent].path; while(*pp&&n<10) d.path[n++]=*pp++; d.path[n++]='.'; }
    char t[4]; int k=0; do{ t[k++]=(char)('0'+port%10); port/=10; }while(port&&k<3);
    while(k) d.path[n++]=t[--k];
    d.path[n]=0;
}
static uint32_t xh_ep_interval(uint32_t speed,uint32_t binterval){
    uint32_t iv;
    if(speed>=3){ iv=binterval>0?binterval-1u:0u; if(iv>15) iv=15; }
    else { iv=xh_log2((binterval?binterval:8)*8u); if(iv<3) iv=3; if(iv>10) iv=10; }
    return iv;
}
static void xh_log_dev(const XhDev& d,const char* msg){
    serial_puts(COM1,"xhci: [ "); serial_puts(COM1,d.path); serial_puts(COM1," ] ");
    serial_puts(COM1,msg); serial_puts(COM1,"\n");
}

static bool xh_hub_setup(int di,const uint8_t* cfg,uint32_t total);   /* below */

/* Bring up one device whose port is already reset and enabled.
 *   parent/pport : hub and hub-port it hangs off (parent=-1: a root port)
 *   route        : xHCI route string (0 for root-port devices)
 * Returns the device index, or -1. A device no class driver wants stays enumerated ("no driver"). */
static int xh_new_device(int parent,uint8_t pport,uint32_t speed,uint8_t root_port,uint8_t depth,uint32_t route){
    int di=-1;
    for(int i=0;i<XH_MAXDEV;i++) if(!g_xh_dev[i].used){ di=i; break; }
    if(di<0){ xh_log("device table full"); return -1; }
    uint32_t slot=0;
    if(!xh_command(0,0,(9u<<10),&slot) || slot==0 || slot>XH_MAXDEV){ xh_log("Enable Slot failed"); return -1; }

    XhDev& d=g_xh_dev[di];
    memset(&d,0,sizeof(d));
    d.used=true; d.slot=(uint8_t)slot; d.speed=(uint8_t)speed; d.root_port=root_port; d.depth=depth;
    d.parent=parent; d.parent_port=pport; d.route=route;
    for(int i=0;i<16;i++) d.child[i]=-1;
    if(speed<=2 && parent>=0){                      /* LS/FS behind a HS hub: that hub's Transaction Translator */
        const XhDev& h=g_xh_dev[parent];
        if(h.speed==3){ d.tt_slot=h.slot; d.tt_port=pport; } else { d.tt_slot=h.tt_slot; d.tt_port=h.tt_port; }
    }
    xh_make_path(d,parent,parent>=0?pport:root_port);
    d.devctx=g_xh_devmem[di][0]; d.inctx=g_xh_devmem[di][1]; d.dbuf=g_xh_devmem[di][7];
    for(int i=0;i<XH_MAXHID;i++) d.hid[i].buf=g_xh_devmem[di][7]+1024+i*64;
    xh_zero(d.devctx,4096); xh_zero(d.inctx,4096);
    xr_init(d.ep0,(XhTrb*)g_xh_devmem[di][2]);
    uint64_t dctx=(uint64_t)(uintptr_t)d.devctx;
    ((uint32_t*)g_xh_dcbaa)[slot*2]=(uint32_t)dctx; ((uint32_t*)g_xh_dcbaa)[slot*2+1]=(uint32_t)(dctx>>32);

    uint32_t mps = speed>=4?512u : speed==3?64u : 8u;                               /* LS/FS start at 8, fixed below */
    uint32_t* ic=xh_ctx(d.inctx,0); ic[0]=0; ic[1]=3u;                              /* add slot + EP0 */
    uint32_t* sc=xh_ctx(d.inctx,1);
    sc[0]=(route&0xFFFFFu)|(speed<<20)|(1u<<27);
    sc[1]=((uint32_t)root_port<<16);
    if(d.tt_slot) sc[2]=(uint32_t)d.tt_slot|((uint32_t)d.tt_port<<8);
    uint32_t* e0=xh_ctx(d.inctx,2);
    e0[1]=(3u<<1)|(4u<<3)|(mps<<16);
    uint64_t r0=xr_phys(d.ep0,0)|1u; e0[2]=(uint32_t)r0; e0[3]=(uint32_t)(r0>>32); e0[4]=8;
    uint64_t ictx=(uint64_t)(uintptr_t)d.inctx;
    if(!xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(11u<<10)|(slot<<24))){     /* Address Device */
        xh_free_dev(d); return -1;
    }
    xh_delay(10);

    /* device descriptor (the first 8 bytes tell us EP0's real max packet size) */
    if(!xh_control(d,0x80,6,0x0100,0,8,true)){ xh_free_dev(d); return -1; }
    uint32_t real_mps=d.dbuf[7];
    if((speed==1||speed==2) && real_mps!=0 && real_mps!=mps){                       /* LS/FS: fix EP0 packet size */
        uint32_t* oe=xh_ctx(d.devctx,1);              /* output ctx: [0]=slot [1]=EP0 */
        xh_zero(d.inctx,4096);
        ic=xh_ctx(d.inctx,0); ic[1]=2u;
        uint32_t* ne=xh_ctx(d.inctx,2);
        for(uint32_t k=0;k<5;k++) ne[k]=oe[k];
        ne[1]=(ne[1]&0xFFFFu)|(real_mps<<16);
        xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(13u<<10)|(slot<<24));       /* Evaluate Context */
    }
    if(!xh_control(d,0x80,6,0x0100,0,18,true)){ xh_free_dev(d); return -1; }
    d.vid=(uint16_t)(d.dbuf[8]|(d.dbuf[9]<<8)); d.pid=(uint16_t)(d.dbuf[10]|(d.dbuf[11]<<8)); d.dclass=d.dbuf[4];
    serial_puts(COM1,"xhci: device [ "); serial_puts(COM1,d.path); serial_puts(COM1," ] vid=");
    serial_hex(COM1,d.vid); serial_puts(COM1," pid="); serial_hex(COM1,d.pid);
    serial_puts(COM1," class="); serial_hex(COM1,d.dclass);
    serial_puts(COM1," speed="); serial_hex(COM1,speed); serial_puts(COM1,"\n");

    /* configuration descriptor (copied out: later control transfers reuse dbuf) */
    uint8_t cfg[256];
    if(!xh_control(d,0x80,6,0x0200,0,9,true)){ xh_free_dev(d); return -1; }
    uint32_t total=d.dbuf[2]|(d.dbuf[3]<<8); if(total>255) total=255; if(total<9) total=9;
    if(!xh_control(d,0x80,6,0x0200,0,(uint16_t)total,true)){ xh_free_dev(d); return -1; }
    for(uint32_t i=0;i<total;i++) cfg[i]=d.dbuf[i];
    uint8_t cfgval=cfg[5];
    if(!xh_control(d,0x00,9,cfgval,0,0,false)){ xh_free_dev(d); return -1; }        /* SET_CONFIGURATION */

    if(d.dclass==9){                                                                /* ---- hub ---- */
        if(!xh_hub_setup(di,cfg,total)) xh_log_dev(d,"hub could not be set up (kept, no driver)");
        xh_update_status();
        return di;
    }

    /* ---- class drivers: HID ---- */
    int nb=usb_hid_probe(d,cfg,total);
    if(nb<=0){
        xh_log_dev(d,"no class driver for this device (kept for lsusb)");
        return di;
    }
    uint32_t maxdci=1;
    for(int i=0;i<d.nhid;i++) if(d.hid[i].bound && d.hid[i].dci>maxdci) maxdci=d.hid[i].dci;
    { uint32_t* os=xh_ctx(d.devctx,0); uint32_t* ns; xh_zero(d.inctx,4096);
      ic=xh_ctx(d.inctx,0); ic[0]=0; ic[1]=1u;
      ns=xh_ctx(d.inctx,1); for(uint32_t k=0;k<8;k++) ns[k]=os[k];
      ns[0]=(ns[0]&0x07FFFFFFu)|(maxdci<<27);
      for(int i=0;i<d.nhid;i++){
          XhHid& h=d.hid[i];
          if(!h.bound) continue;
          ic[1]|=(1u<<h.dci);
          xr_init(h.ring,(XhTrb*)g_xh_devmem[di][3+i]);
          uint32_t* ep=xh_ctx(d.inctx,1+h.dci);
          ep[0]=(xh_ep_interval(speed,h.interval)<<16);
          ep[1]=(3u<<1)|(7u<<3)|((uint32_t)h.maxpkt<<16);                       /* CErr=3, Interrupt IN */
          uint64_t rp=xr_phys(h.ring,0)|1u; ep[2]=(uint32_t)rp; ep[3]=(uint32_t)(rp>>32);
          ep[4]=8u|((uint32_t)h.maxpkt<<16);
      } }
    if(!xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(12u<<10)|(slot<<24))){      /* Configure Endpoint */
        xh_log_dev(d,"Configure Endpoint failed"); xh_free_dev(d); return -1;
    }
    for(int i=0;i<d.nhid;i++){
        XhHid& h=d.hid[i];
        if(!h.bound) continue;
        h.active=true; xh_hid_count(h,+1);
        xh_hid_queue(d,h);
    }
    xh_log_dev(d,"HID ready");
    xh_update_status();
    return di;
}

/* ───────────────────────── hubs ───────────────────────── */
static bool xh_hub_get_status(XhDev& d,uint32_t p,uint16_t* st,uint16_t* ch){
    if(!xh_control(d,0xA3,0,0,(uint16_t)p,4,true)) return false;                    /* GET_STATUS(port) */
    *st=(uint16_t)(d.dbuf[0]|(d.dbuf[1]<<8)); *ch=(uint16_t)(d.dbuf[2]|(d.dbuf[3]<<8));
    return true;
}
static void xh_hub_clear(XhDev& d,uint32_t p,uint16_t selector){
    (void)xh_control(d,0x23,1,selector,(uint16_t)p,0,false);                         /* CLEAR_FEATURE */
}

static bool xh_hub_setup(int di,const uint8_t* cfg,uint32_t total){
    XhDev& d=g_xh_dev[di];
    bool ss=(d.speed>=4);
    uint8_t iproto=0;
    for(uint32_t p=0;p+2<=total && cfg[p]>=2;p+=cfg[p]) if(cfg[p+1]==4 && cfg[p]>=9 && cfg[p+5]==9){ iproto=cfg[p+7]; break; }
    if(ss) (void)xh_control(d,0x20,12,d.depth,0,0,false);                            /* SET_HUB_DEPTH */
    if(!xh_control(d,0xA0,6,(uint16_t)((ss?0x2A:0x29)<<8),0,ss?12:9,true)){ xh_log_dev(d,"hub descriptor read failed"); return false; }
    uint32_t np=d.dbuf[2];
    if(np<1||np>15){ xh_log_dev(d,"hub reports an unusable port count"); return false; }
    uint16_t chars=(uint16_t)(d.dbuf[3]|(d.dbuf[4]<<8)); uint32_t ttt=(chars>>5)&3u, pg=d.dbuf[5];
    d.nports=(uint8_t)np;

    /* tell the controller this slot is a hub (needed for Transaction Translator scheduling) */
    uint32_t* os=xh_ctx(d.devctx,0);
    xh_zero(d.inctx,4096);
    uint32_t* ic=xh_ctx(d.inctx,0); ic[1]=1u;
    uint32_t* ns=xh_ctx(d.inctx,1); for(uint32_t k=0;k<8;k++) ns[k]=os[k];
    ns[0]|=(1u<<26); if(d.speed==3 && iproto==2) ns[0]|=(1u<<25);                    /* Hub, MTT */
    ns[1]=(ns[1]&0x00FFFFFFu)|(np<<24);
    ns[2]=(ns[2]&~(3u<<16))|(ttt<<16);
    uint64_t ictx=(uint64_t)(uintptr_t)d.inctx;
    if(!xh_command((uint32_t)ictx,(uint32_t)(ictx>>32),(12u<<10)|((uint32_t)d.slot<<24)))
        xh_log_dev(d,"hub: Configure Endpoint (slot update) failed, trying anyway");

    for(uint32_t p=1;p<=np;p++) (void)xh_control(d,0x23,3,8,(uint16_t)p,0,false);   /* SET_FEATURE(PORT_POWER) */
    uint32_t wait=pg*2u; if(wait<100) wait=100; xh_delay(wait);
    d.is_hub=true; g_xh_n_hub++;
    serial_puts(COM1,"xhci: hub [ "); serial_puts(COM1,d.path); serial_puts(COM1," ] ready, ports=");
    serial_hex(COM1,np); serial_puts(COM1,ss?" (SuperSpeed hub: untested)\n":"\n");
    return true;
}

/* A device appeared on hub port p: reset it, learn its speed, enumerate it. */
static bool xh_hub_port_connect(int di,uint32_t p){
    XhDev& d=g_xh_dev[di];
    bool ss=(d.speed>=4);
    (void)xh_control(d,0x23,3,4,(uint16_t)p,0,false);                                /* SET_FEATURE(PORT_RESET) */
    uint16_t st=0,ch=0; bool done=false; uint32_t t0=xh_ms();
    while((uint32_t)(xh_ms()-t0)<700){
        xh_delay(20);
        if(!xh_hub_get_status(d,p,&st,&ch)) return false;
        if(ch&(1u<<4)){ done=true; break; }                                          /* C_PORT_RESET */
    }
    if(!done){ xh_log_dev(d,"hub port reset timeout"); return false; }
    xh_hub_clear(d,p,20);
    if(!xh_hub_get_status(d,p,&st,&ch)) return false;
    if(!(st&1u) || !(st&2u)){ xh_log_dev(d,"hub port not enabled after reset"); return false; }
    uint32_t speed=ss?4u:((st&(1u<<10))?3u:((st&(1u<<9))?2u:1u));                   /* USB2 hub: HS bit 10, LS bit 9 */
    xh_delay(20);                                                                    /* reset recovery */
    uint32_t nr=d.route|((uint32_t)(p>15?15:p)<<(4*d.depth));
    int c=xh_new_device(di,(uint8_t)p,speed,d.root_port,(uint8_t)(d.depth+1),nr);
    if(c<0) return false;
    d.child[p]=c;
    return true;
}

static void xh_hub_poll(int di){
    XhDev& d=g_xh_dev[di];
    for(uint32_t p=1;p<=d.nports && xh_ready && d.used;p++){
        uint16_t st,ch;
        if(!xh_hub_get_status(d,p,&st,&ch)) continue;
        for(int b=0;b<5;b++) if(ch&(1u<<b)) xh_hub_clear(d,p,(uint16_t)(16+b));      /* ack C_PORT_* */
        if(d.speed>=4){ if(ch&(1u<<5)) xh_hub_clear(d,p,29); if(ch&(1u<<6)) xh_hub_clear(d,p,25); }
        bool present=(st&1u)!=0; int c=d.child[p];
        if(c>=0 && !present){
            xh_log_dev(d,"device removed from hub port");
            xh_free_tree(c); d.child[p]=-1; xh_update_status();
        } else if(c<0 && present){
            if(d.tries[p]<4){ d.tries[p]++; xh_hub_port_connect(di,p); xh_update_status(); }
        } else if(!present) d.tries[p]=0;
    }
}

/* ───────────────────────── root ports ───────────────────────── */
/* Reset root port `port` (1-based) and bring the device behind it up. */
static bool xh_enumerate(uint32_t port){
    uint32_t psc=xh_r32(xh_op,XH_PORTSC(port));
    if(!(psc&1u)) return false;
    if(!(psc&(1u<<9))){ xh_w32(xh_op,XH_PORTSC(port),(psc&~XH_PORT_RW1C)|(1u<<9)); xh_delay(20); }  /* port power */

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
    return xh_new_device(-1,0,speed,(uint8_t)port,0,0)>=0;
}

/* ───────────────────────── hot-plug scan ───────────────────────── */
static uint32_t g_xh_next_scan=0;
static void xh_scan_ports(){
    for(uint32_t p=1;p<=xh_maxports && p<64 && xh_ready;p++){
        uint32_t psc=xh_r32(xh_op,XH_PORTSC(p));
        if(psc&(0x7Fu<<17)) xh_w32(xh_op,XH_PORTSC(p),(psc&~XH_PORT_RW1C)|(psc&(0x7Fu<<17))); /* ack changes */
        bool present=psc&1u;
        int di=-1; for(int i=0;i<XH_MAXDEV;i++) if(g_xh_dev[i].used && g_xh_dev[i].parent<0 && g_xh_dev[i].root_port==p) di=i;
        if(di>=0 && !present){ xh_log_hex("device removed from root port ",p); xh_free_tree(di); xh_update_status(); }
        else if(di<0 && present){
            if(g_xh_port_tries[p]<6){
                g_xh_port_tries[p]++;
                if(xh_enumerate(p)) g_xh_port_tries[p]=0;
                xh_update_status();
            }
        } else if(!present) g_xh_port_tries[p]=0;
    }
    for(int i=0;i<XH_MAXDEV && xh_ready;i++) if(g_xh_dev[i].used && g_xh_dev[i].is_hub) xh_hub_poll(i);
}

/* ───────────────────────── lsusb ───────────────────────── */
static const char* xh_speed_name(uint32_t s){ switch(s){ case 1: return "FS"; case 2: return "LS"; case 3: return "HS"; case 4: return "SS"; case 5: return "SS+"; } return "?"; }

/* Terminal `lsusb`: one device per call (index 0..n-1), returns 0 when finished. */
extern "C" int lsusb_line(int idx,char* out,int cap){
    int count=0; for(int i=0;i<XH_MAXDEV;i++) if(g_xh_dev[i].used) count++;
    char b[96]; int n=0;
    auto cat=[&](const char* a){ while(*a&&n<94) b[n++]=*a++; };
    auto hex4=[&](uint16_t v){ static const char* h="0123456789abcdef"; b[n++]=h[(v>>12)&15]; b[n++]=h[(v>>8)&15]; b[n++]=h[(v>>4)&15]; b[n++]=h[v&15]; };
    auto hex2=[&](uint8_t v){ static const char* h="0123456789abcdef"; b[n++]=h[(v>>4)&15]; b[n++]=h[v&15]; };
    if(count==0){
        if(idx!=0) return 0;
        cat(g_usb_status);
    } else {
        int seen=0,found=-1; for(int i=0;i<XH_MAXDEV;i++) if(g_xh_dev[i].used){ if(seen++==idx){ found=i; break; } }
        if(found<0) return 0;
        const XhDev& d=g_xh_dev[found];
        cat("["); cat(d.path); cat("] "); hex4(d.vid); cat(":"); hex4(d.pid); cat(" "); cat(xh_speed_name(d.speed)); cat(" ");
        if(d.is_hub){ cat("hub, "); char t[4]; t[0]=(char)('0'+d.nports/10); t[1]=(char)('0'+d.nports%10); t[2]=0; cat(d.nports>=10?t:t+1); cat(" ports"); }
        else {
            bool any=false;
            for(int i=0;i<d.nhid;i++) if(d.hid[i].active){
                if(any) cat("+"); any=true;
                if(d.hid[i].is_ptr) cat(d.hid[i].is_abs?"pointer(abs)":"mouse");
                else if(d.hid[i].is_kbd) cat("keyboard");
                else if(d.hid[i].is_cons) cat("media-keys");
                else cat("hid");
            }
            if(!any){ cat("no driver (class "); hex2(d.dclass); cat(")"); }
        }
    }
    b[n]=0; int k=0; while(b[k]&&k<cap-1){ out[k]=b[k]; k++; } out[k]=0; return 1;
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
    usb_hid_tick(now);                                                              /* typematic key repeat */
    if((int32_t)(now-g_xh_next_scan)>=0){ g_xh_next_scan=now+400; xh_scan_ports(); }
    bool d=g_xh_dirty; g_xh_dirty=false; return d;
}

#include "usb_hid.h"

#endif
