/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_HID_PARSER_H
#define LIGHTOS_HID_PARSER_H
/*
 * kernel/usb/hid_parser.h — HID report descriptor parser and report decoders
 * ============================================================================
 * Boot-protocol devices have a fixed 3/8-byte report and need no parsing. Everything
 * else (gaming mice with 16-bit axes or report IDs, absolute "tablet" pointers such as the
 * USB tablet every VM offers, keyboards with N-key rollover, extra "consumer" keys such as
 * volume/mute) describes its report layout in a *report descriptor*. This file turns that
 * descriptor into a small list of fields and decodes input reports with it.
 *
 * It depends on nothing but <stdint.h>, so it can be unit-tested on a normal PC.
 *
 * Only fields the OS can use are kept (generic-desktop X/Y/Wheel, buttons, keyboard usages,
 * consumer usages); every other input item still advances the bit position correctly.
 */
#include <stdint.h>

#define HID_MAX_FIELDS 28
#define HID_MAX_IDS    8

#define HF_RELATIVE 1u   /* relative value (mouse movement) */
#define HF_ARRAY    2u   /* array item: each element holds a usage (key code) */
#define HF_RANGE    4u   /* variable item covering consecutive usages usage..usage_max, 1 element each */

struct HidField {
    uint16_t usage_page, usage, usage_max;
    uint8_t  report_id;
    uint16_t bit_off;                 /* inside the payload (the report-ID byte, if any, is not counted) */
    uint8_t  size;                    /* bits per element */
    uint8_t  count;                   /* elements */
    int32_t  lmin, lmax;
    uint8_t  flags;
};

struct HidProfile {
    HidField f[HID_MAX_FIELDS];
    int      n;
    bool     uses_ids;
    uint8_t  ids[HID_MAX_IDS];
    uint16_t id_bits[HID_MAX_IDS];    /* total input bits per report ID */
    int      nid;
    bool     has_rel_pointer, has_abs_pointer, has_keyboard, has_consumer;
    uint16_t max_report_bytes;        /* largest input report, including the ID byte */
};

static inline int hid_id_slot(HidProfile& p,uint8_t id){
    for(int i=0;i<p.nid;i++) if(p.ids[i]==id) return i;
    if(p.nid>=HID_MAX_IDS) return -1;
    p.ids[p.nid]=id; p.id_bits[p.nid]=0; return p.nid++;
}

/* Is this usage worth keeping? (everything else is skipped but still counted in the layout) */
static inline bool hid_relevant(uint16_t page,uint16_t usage,uint16_t usage_max,bool range){
    if(page==0x01) return usage==0x30||usage==0x31||usage==0x38;            /* X, Y, Wheel */
    if(page==0x09) return true;                                              /* buttons */
    if(page==0x07) return true;                                              /* keyboard / keypad */
    if(page==0x0C) return true;                                              /* consumer control */
    (void)usage_max; (void)range;
    return false;
}

static void hid_add_field(HidProfile& p,uint16_t page,uint16_t usage,uint16_t umax,uint8_t rid,
                          uint32_t off,uint32_t size,uint32_t count,int32_t lmin,int32_t lmax,uint8_t flags){
    if(p.n>=HID_MAX_FIELDS || count==0 || count>255 || size==0 || size>32) return;
    HidField& f=p.f[p.n++];
    f.usage_page=page; f.usage=usage; f.usage_max=umax; f.report_id=rid;
    f.bit_off=(uint16_t)off; f.size=(uint8_t)size; f.count=(uint8_t)count;
    f.lmin=lmin; f.lmax=lmax; f.flags=flags;
}

static void hid_parse(const uint8_t* d,int len,HidProfile& p){
    p.n=0; p.uses_ids=false; p.nid=0; p.max_report_bytes=0;
    p.has_rel_pointer=p.has_abs_pointer=p.has_keyboard=p.has_consumer=false;

    uint16_t usage_page=0; int32_t lmin=0,lmax=0; uint32_t rsize=0,rcount=0; uint8_t rid=0;
    struct Glob { uint16_t page; int32_t lmin,lmax; uint32_t size,count; uint8_t id; } stack[4]; int sp=0;
    uint16_t usages[24]; int nusage=0; int64_t umin=-1,umax=-1;

    int i=0;
    while(i<len){
        uint8_t b=d[i++];
        if(b==0xFE){ if(i+1>=len) break; i+=2+d[i]; continue; }              /* long item: skip */
        int sz=b&3; if(sz==3) sz=4;
        int type=(b>>2)&3, tag=b>>4;
        if(i+sz>len) break;
        uint32_t u=0; for(int k=0;k<sz;k++) u|=(uint32_t)d[i+k]<<(8*k);
        int32_t s=(sz==1)?(int32_t)(int8_t)u:(sz==2)?(int32_t)(int16_t)u:(int32_t)u;
        i+=sz;

        if(type==1){                                                          /* global */
            switch(tag){
                case 0: usage_page=(uint16_t)u; break;
                case 1: lmin=s; break;
                case 2: lmax=(lmin<0)?s:(int32_t)u; break;                    /* unsigned max when min >= 0 */
                case 7: rsize=u; break;
                case 8: rid=(uint8_t)u; p.uses_ids=true; break;
                case 9: rcount=u; break;
                case 10: if(sp<4){ stack[sp].page=usage_page; stack[sp].lmin=lmin; stack[sp].lmax=lmax;
                                    stack[sp].size=rsize; stack[sp].count=rcount; stack[sp].id=rid; sp++; } break;
                case 11: if(sp>0){ sp--; usage_page=stack[sp].page; lmin=stack[sp].lmin; lmax=stack[sp].lmax;
                                    rsize=stack[sp].size; rcount=stack[sp].count; rid=stack[sp].id; } break;
            }
        } else if(type==2){                                                   /* local */
            switch(tag){
                case 0: if(nusage<24) usages[nusage++]=(uint16_t)(sz==4?(u&0xFFFF):u); break;
                case 1: umin=(int64_t)u; break;
                case 2: umax=(int64_t)u; break;
            }
        } else if(type==0){                                                   /* main */
            if(tag==8){                                                       /* Input */
                int slot=hid_id_slot(p,rid);
                if(slot>=0){
                    uint32_t off=p.id_bits[slot], total=rsize*rcount;
                    bool constant=(u&1)!=0, variable=(u&2)!=0, relative=(u&4)!=0;
                    if(!constant){
                        uint8_t fl=relative?HF_RELATIVE:0;
                        if(variable){
                            if(nusage==0 && umin>=0 && umax>=umin){            /* one range field (buttons, bitmap keys) */
                                if(hid_relevant(usage_page,(uint16_t)umin,(uint16_t)umax,true))
                                    hid_add_field(p,usage_page,(uint16_t)umin,(uint16_t)umax,rid,off,rsize,rcount,lmin,lmax,(uint8_t)(fl|HF_RANGE));
                            } else {
                                for(uint32_t k=0;k<rcount;k++){
                                    uint16_t us=nusage?usages[k<(uint32_t)nusage?k:(uint32_t)nusage-1]:0;
                                    if(nusage==0 && umin>=0) us=(uint16_t)(umin+k);
                                    if(hid_relevant(usage_page,us,us,false))
                                        hid_add_field(p,usage_page,us,us,rid,off+k*rsize,rsize,1,lmin,lmax,fl);
                                }
                            }
                        } else {                                               /* array: every element carries a usage */
                            uint16_t first=(umin>=0)?(uint16_t)umin:(nusage?usages[0]:0);
                            uint16_t last =(umax>=0)?(uint16_t)umax:first;
                            if(hid_relevant(usage_page,first,last,true))
                                hid_add_field(p,usage_page,first,last,rid,off,rsize,rcount,lmin,lmax,(uint8_t)(fl|HF_ARRAY));
                        }
                    }
                    p.id_bits[slot]=(uint16_t)(off+total);
                }
            }
            nusage=0; umin=umax=-1;                                           /* locals reset after every main item */
        }
    }
    for(int k=0;k<p.nid;k++){
        uint16_t bytes=(uint16_t)((p.id_bits[k]+7)/8+(p.uses_ids?1:0));
        if(bytes>p.max_report_bytes) p.max_report_bytes=bytes;
    }
    bool x=false,y=false,xr=false;
    for(int k=0;k<p.n;k++){
        const HidField& f=p.f[k];
        if(f.usage_page==0x01 && f.usage==0x30){ x=true; if(f.flags&HF_RELATIVE) xr=true; }
        if(f.usage_page==0x01 && f.usage==0x31) y=true;
        if(f.usage_page==0x07) p.has_keyboard=true;
        if(f.usage_page==0x0C) p.has_consumer=true;
    }
    if(x&&y){ if(xr) p.has_rel_pointer=true; else p.has_abs_pointer=true; }
}

/* ── bit access ─────────────────────────────────────────────────────────── */
static inline uint32_t hid_bits(const uint8_t* b,int blen,uint32_t off,uint32_t size){
    uint32_t v=0;
    for(uint32_t k=0;k<size;k++){
        uint32_t bit=off+k, byte=bit>>3;
        if((int)byte<blen && ((b[byte]>>(bit&7))&1)) v|=1u<<k;
    }
    return v;
}
static inline int32_t hid_signed(uint32_t v,uint32_t size){
    if(size<32 && ((v>>(size-1))&1)) v|=~0u<<size;
    return (int32_t)v;
}
/* Find the payload of an input report and its report ID. Returns false if the ID is unknown. */
static inline bool hid_payload(const HidProfile& p,const uint8_t* buf,int len,const uint8_t** payload,int* plen,uint8_t* id){
    if(len<=0) return false;
    if(p.uses_ids){
        *id=buf[0]; *payload=buf+1; *plen=len-1;
        for(int i=0;i<p.nid;i++) if(p.ids[i]==*id) return true;
        return false;
    }
    *id=0; *payload=buf; *plen=len; return true;
}

/* ── pointer ────────────────────────────────────────────────────────────── */
struct HidPtr { bool valid; int dx,dy,wheel; uint8_t buttons; bool abs; int ax,ay; /* ax/ay: 0..32767 */ };

static bool hid_decode_pointer(const HidProfile& p,const uint8_t* buf,int len,HidPtr& o){
    o.valid=false; o.dx=o.dy=o.wheel=0; o.buttons=0; o.abs=false; o.ax=o.ay=0;
    const uint8_t* pl; int pn; uint8_t id;
    if(!hid_payload(p,buf,len,&pl,&pn,&id)) return false;
    bool got=false;
    for(int k=0;k<p.n;k++){
        const HidField& f=p.f[k];
        if(f.report_id!=id) continue;
        if(f.usage_page==0x09){                                               /* buttons */
            if(f.flags&HF_RANGE){
                for(uint32_t e=0;e<f.count&&e<8;e++)
                    if(hid_bits(pl,pn,f.bit_off+e*f.size,f.size)) o.buttons|=(uint8_t)(1u<<e);
            } else if(f.usage>=1 && f.usage<=8){
                if(hid_bits(pl,pn,f.bit_off,f.size)) o.buttons|=(uint8_t)(1u<<(f.usage-1));
            }
        } else if(f.usage_page==0x01 && (f.usage==0x30||f.usage==0x31||f.usage==0x38)){
            uint32_t raw=hid_bits(pl,pn,f.bit_off,f.size);
            int32_t v=(f.lmin<0)?hid_signed(raw,f.size):(int32_t)raw;
            if(f.flags&HF_RELATIVE){
                if(f.usage==0x30) o.dx=v; else if(f.usage==0x31) o.dy=v; else o.wheel=v;
                got=true;
            } else if(f.usage!=0x38){
                int64_t span=(int64_t)f.lmax-f.lmin; if(span<=0) span=1;
                int64_t n=((int64_t)v-f.lmin)*32767/span; if(n<0) n=0; if(n>32767) n=32767;
                if(f.usage==0x30) o.ax=(int)n; else o.ay=(int)n;
                o.abs=true; got=true;
            }
        }
    }
    o.valid=got; return got;
}

/* ── keyboard ───────────────────────────────────────────────────────────── */
struct HidKbd { uint8_t mods; uint8_t keys[24]; int nkeys; };
static bool hid_decode_keyboard(const HidProfile& p,const uint8_t* buf,int len,HidKbd& o){
    o.mods=0; o.nkeys=0;
    const uint8_t* pl; int pn; uint8_t id;
    if(!hid_payload(p,buf,len,&pl,&pn,&id)) return false;
    bool got=false;
    for(int k=0;k<p.n;k++){
        const HidField& f=p.f[k];
        if(f.report_id!=id || f.usage_page!=0x07) continue;
        got=true;
        if(f.flags&HF_ARRAY){
            for(uint32_t e=0;e<f.count;e++){
                uint32_t v=hid_bits(pl,pn,f.bit_off+e*f.size,f.size);
                if(v==0) continue;
                uint32_t us=f.usage+(v-(uint32_t)(f.lmin<0?0:f.lmin));
                if(us>=4 && us<=0xDD && o.nkeys<24) o.keys[o.nkeys++]=(uint8_t)us;
            }
        } else {
            uint32_t n=(f.flags&HF_RANGE)?f.count:1;
            for(uint32_t e=0;e<n;e++){
                if(!hid_bits(pl,pn,f.bit_off+e*f.size,f.size)) continue;
                uint32_t us=f.usage+e;
                if(us>=0xE0 && us<=0xE7) o.mods|=(uint8_t)(1u<<(us-0xE0));
                else if(us>=4 && us<=0xDD && o.nkeys<24) o.keys[o.nkeys++]=(uint8_t)us;
            }
        }
    }
    return got;
}

/* ── consumer control (volume, mute, play/pause ...) ────────────────────── */
struct HidCons { uint16_t usages[12]; int n; };
static bool hid_decode_consumer(const HidProfile& p,const uint8_t* buf,int len,HidCons& o){
    o.n=0;
    const uint8_t* pl; int pn; uint8_t id;
    if(!hid_payload(p,buf,len,&pl,&pn,&id)) return false;
    bool got=false;
    for(int k=0;k<p.n;k++){
        const HidField& f=p.f[k];
        if(f.report_id!=id || f.usage_page!=0x0C) continue;
        got=true;
        if(f.flags&HF_ARRAY){
            for(uint32_t e=0;e<f.count;e++){
                uint32_t v=hid_bits(pl,pn,f.bit_off+e*f.size,f.size);
                if(v && o.n<12) o.usages[o.n++]=(uint16_t)(f.usage+(v-(uint32_t)(f.lmin<0?0:f.lmin)));
            }
        } else {
            uint32_t n=(f.flags&HF_RANGE)?f.count:1;
            for(uint32_t e=0;e<n;e++)
                if(hid_bits(pl,pn,f.bit_off+e*f.size,f.size) && o.n<12) o.usages[o.n++]=(uint16_t)(f.usage+e);
        }
    }
    return got;
}

#endif
