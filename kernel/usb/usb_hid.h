/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef USB_HID_H
#define USB_HID_H
/*
 * kernel/usb/usb_hid.h — HID class driver (included at the end of xhci.h)
 * ============================================================================
 * Interfaces of class 3 are bound in one of two ways:
 *   BOOT protocol  (interface subclass 1): fixed 3-byte mouse / 8-byte keyboard report.
 *                  Simple and rock solid; used whenever the device offers it.
 *   REPORT protocol (everything else): the report descriptor is fetched and parsed
 *                  (hid_parser.h). Covers mice with 16-bit axes / report IDs, absolute
 *                  pointers (the USB tablet every VM offers), N-key-rollover keyboards and
 *                  consumer keys (volume up/down, mute).
 * Keyboard reports become PS/2 set-1 scan codes pushed into the same ring buffer the PS/2
 * IRQ uses, so nothing else in the OS cares where a key came from.
 */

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

/* ── keyboard: shared by boot and report protocol ────────────────────── */
static void xh_kbd_apply(XhHid& h,uint8_t mods,const uint8_t* keys,int nkeys){
    /* modifiers: LCtrl LShift LAlt LGui RCtrl RShift RAlt RGui */
    static const uint16_t mod_sc[8]={0x1D,0x2A,0x38,0x15B,0x11D,0x36,0x138,0x15C};
    for(int b=0;b<8;b++){
        bool was=(h.prev_mods>>b)&1, is=(mods>>b)&1;
        if(was!=is) xh_push_sc(mod_sc[b],!is);
    }
    for(int i=0;i<h.prev_n;i++){                                    /* released keys */
        uint8_t k=h.prev_keys[i]; bool still=false;
        for(int j=0;j<nkeys;j++) if(keys[j]==k) still=true;
        if(!still){ xh_push_sc(xh_hid_to_sc(k),true); if(g_xh_rep_key==k) g_xh_rep_key=0; }
    }
    for(int i=0;i<nkeys;i++){                                       /* newly pressed keys */
        uint8_t k=keys[i]; if(k<4) continue;                        /* 0..3 = none / rollover / errors */
        bool was=false; for(int j=0;j<h.prev_n;j++) if(h.prev_keys[j]==k) was=true;
        if(!was){ xh_push_sc(xh_hid_to_sc(k),false); g_xh_rep_key=k; g_xh_rep_next=xh_ms()+500; }
    }
    h.prev_mods=mods; h.prev_n=0;
    for(int i=0;i<nkeys && h.prev_n<24;i++) if(keys[i]>=4) h.prev_keys[h.prev_n++]=keys[i];
}
static void usb_hid_tick(uint32_t now){                             /* typematic repeat, called from xhci_poll() */
    if(g_xh_rep_key && (int32_t)(now-g_xh_rep_next)>=0){
        xh_push_sc(xh_hid_to_sc(g_xh_rep_key),false);
        g_xh_rep_next=now+33;
    }
}
static void xh_cons_apply(XhHid& h,const HidCons& c){               /* volume / mute / media keys: act on key-down */
    for(int i=0;i<c.n;i++){
        bool was=false; for(int j=0;j<h.prev_ncons;j++) if(h.prev_cons[j]==c.usages[i]) was=true;
        if(!was && g_usb_media_hook){ g_usb_media_hook(c.usages[i]); g_xh_dirty=true; }
    }
    h.prev_ncons=0;
    for(int i=0;i<c.n && h.prev_ncons<12;i++) h.prev_cons[h.prev_ncons++]=c.usages[i];
}

/* ── interrupt transfers ─────────────────────────────────────────────── */
static uint32_t xh_hid_len(const XhHid& h){
    uint32_t cap=(h.mode==HID_MODE_REPORT)?64u:8u;
    return h.maxpkt>cap?cap:h.maxpkt;
}
static void xh_hid_queue(XhDev& d,XhHid& h){
    uint64_t b=(uint64_t)(uintptr_t)h.buf;
    uint32_t len=xh_hid_len(h);
    for(uint32_t i=0;i<len;i++) h.buf[i]=0;
    xr_push(h.ring,(uint32_t)b,(uint32_t)(b>>32),len,(1u<<10)|(1u<<5)|(1u<<2));   /* Normal, IOC, ISP */
    xh_ring_db(d.slot,h.dci);
}
static void xh_hid_report(XhHid& h,uint32_t got){
    const uint8_t* b=h.buf;
    if(h.mode==HID_MODE_BOOT_MOUSE){
        if(got>=3 && g_xh_mouse){ g_xh_mouse->FeedUsb(b[0],(int8_t)b[1],(int8_t)b[2]); g_xh_dirty=true; }
    } else if(h.mode==HID_MODE_BOOT_KBD){
        if(got>=8) xh_kbd_apply(h,b[0],b+2,6);
    } else {
        if(h.is_ptr && g_xh_mouse){
            HidPtr p;
            if(hid_decode_pointer(h.prof,b,(int)got,p)){
                if(p.abs) g_xh_mouse->FeedUsbAbs(p.buttons,p.ax*(int)SW/32768,p.ay*(int)SH/32768);
                else      g_xh_mouse->FeedUsb(p.buttons,p.dx,p.dy);
                g_xh_dirty=true;
            }
        }
        if(h.is_kbd){ HidKbd k; if(hid_decode_keyboard(h.prof,b,(int)got,k)) xh_kbd_apply(h,k.mods,k.keys,k.nkeys); }
        if(h.is_cons){ HidCons c; if(hid_decode_consumer(h.prof,b,(int)got,c)) xh_cons_apply(h,c); }
    }
}
static void xh_hid_done(XhDev& d,XhHid& h,uint32_t code,uint32_t resid){
    if(code==1 || code==13){                                        /* success / short packet */
        uint32_t want=xh_hid_len(h);
        xh_hid_report(h,want>resid?want-resid:0);
        xh_hid_queue(d,h);
    } else if(code==6){                                             /* stall: recover the endpoint */
        xh_cmd_reset_ep(d,h.dci,h.ring);
        xh_hid_queue(d,h);
    } else if(code==4 || code==3 || code==9){                       /* transient bus errors */
        xh_hid_queue(d,h);
    }                                                               /* else: leave it stopped */
}

/* ── binding ─────────────────────────────────────────────────────────── */
static int usb_hid_probe(XhDev& d,const uint8_t* cfg,uint32_t total){
    struct Cand { uint8_t iface,sub,proto,ep,maxpkt,interval; uint16_t rlen; } c[XH_MAXHID];
    int nc=0; bool want=false,got_ep=false; uint8_t ifn=0,sub=0,proto=0; uint16_t rlen=0;
    for(uint32_t p=0;p+2<=total && cfg[p]>=2;p+=cfg[p]){
        uint8_t len=cfg[p], type=cfg[p+1];
        if(type==4 && len>=9){                                      /* interface */
            ifn=cfg[p+2]; want=(cfg[p+3]==0 && cfg[p+5]==3); sub=cfg[p+6]; proto=cfg[p+7]; rlen=0; got_ep=false;
        } else if(type==0x21 && want && len>=9){                    /* HID descriptor: length of the report descriptor */
            uint32_t nd=cfg[p+5];
            for(uint32_t k=0;k<nd && p+9+3*k<=total;k++)
                if(cfg[p+6+3*k]==0x22) rlen=(uint16_t)(cfg[p+7+3*k]|(cfg[p+8+3*k]<<8));
        } else if(type==5 && len>=7 && want && !got_ep && nc<XH_MAXHID){   /* endpoint */
            uint8_t addr=cfg[p+2], attr=cfg[p+3];
            if((attr&3)==3 && (addr&0x80)){
                Cand& k=c[nc++]; k.iface=ifn; k.sub=sub; k.proto=proto; k.ep=addr;
                k.maxpkt=(uint8_t)(cfg[p+4]>64?64:cfg[p+4]); k.interval=cfg[p+6]; k.rlen=rlen; got_ep=true;
            }
        }
    }
    int bound=0;
    for(int i=0;i<nc && d.nhid<XH_MAXHID;i++){
        XhHid& h=d.hid[d.nhid];
        h.bound=h.active=false; h.is_ptr=h.is_kbd=h.is_cons=h.is_abs=false; h.prev_mods=0; h.prev_n=0; h.prev_ncons=0;
        h.iface=c[i].iface; h.epaddr=c[i].ep; h.dci=(uint8_t)(((c[i].ep&15)*2)+1);
        h.maxpkt=c[i].maxpkt; h.interval=c[i].interval;
        if(h.maxpkt==0) continue;
        if(c[i].sub==1 && (c[i].proto==1||c[i].proto==2)){          /* boot protocol */
            h.mode=(c[i].proto==1)?HID_MODE_BOOT_KBD:HID_MODE_BOOT_MOUSE;
            (void)xh_control(d,0x21,0x0B,0,h.iface,0,false);        /* SET_PROTOCOL(boot), a stall is fine */
            if(c[i].proto==1) h.is_kbd=true; else h.is_ptr=true;
        } else {                                                    /* report protocol: parse the descriptor */
            uint16_t rl=c[i].rlen; if(rl==0) continue; if(rl>1000) rl=1000;
            if(!xh_control(d,0x81,6,0x2200,h.iface,rl,true)) continue;
            hid_parse(d.dbuf,rl,h.prof);
            h.is_ptr=h.prof.has_rel_pointer||h.prof.has_abs_pointer; h.is_abs=h.prof.has_abs_pointer;
            h.is_kbd=h.prof.has_keyboard; h.is_cons=h.prof.has_consumer;
            if(!(h.is_ptr||h.is_kbd||h.is_cons)){ xh_log_dev(d,"HID interface skipped: no mouse/keyboard/media usages"); continue; }
            h.mode=HID_MODE_REPORT;
        }
        h.bound=true; d.nhid++; bound++;
    }
    return bound;
}

#endif
