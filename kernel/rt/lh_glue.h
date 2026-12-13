/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
/* Kernel side of the web engine: drawing callbacks using the Lightvien AA fonts + FillRect. */
#pragma once
#include "lh_engine.h"
#include "../net/http.h"
extern "C" void lh_serial(const char* s){ serial_log(s); }
extern "C" void lh_panic(const char* why){ serial_log("ENGINE PANIC:"); serial_log(why); for(;;) __asm__ volatile("cli;hlt"); }

static int g_lh_cx=0,g_lh_cy=0,g_lh_cw=1<<20,g_lh_ch=1<<20;
static inline int lh_scale(int size){ return size<=22?1:(size<=34?2:3); }
static int lh_text_w(const char* s,int size,int bold){
    int sc=lh_scale(size),n=0; while(*s){ unsigned cp=utf8_next(&s); if(!cp) break; n++; } return n*9*sc+(bold?1:0);
}
static int lh_font_h(int size,int){ return 18*lh_scale(size); }
static void lh_text(int x,int y,const char* s,int size,int bold,uint32_t col,int){
    int sc=lh_scale(size); int h=18*sc;
    if(y<g_lh_cy||y+h>g_lh_cy+g_lh_ch||x>g_lh_cx+g_lh_cw) return;
    DrawStringScaled(x,y+5*sc,s,sc,col); if(bold) DrawStringScaled(x+1,y+5*sc,s,sc,col);
}
static void lh_rect(int x,int y,int w,int h,uint32_t c){
    int x0=x>g_lh_cx?x:g_lh_cx, y0=y>g_lh_cy?y:g_lh_cy; int x1=x+w<g_lh_cx+g_lh_cw?x+w:g_lh_cx+g_lh_cw, y1=y+h<g_lh_cy+g_lh_ch?y+h:g_lh_cy+g_lh_ch;
    if(x1>x0&&y1>y0) DrawRect(x0,y0,x1-x0,y1-y0,c);
}
static void lh_setclip(int x,int y,int w,int h){ g_lh_cx=x; g_lh_cy=y; g_lh_cw=w; g_lh_ch=h; }
static int lh_load_img(const char*,const char*){ return 0; }
static int lh_img_size(int,int*,int*){ return 0; }
static void lh_img(int,int,int,int,int){}

/* Resolve href against base URL -> absolute http(s) URL. Returns false for non-http schemes / fragments. */
static bool lh_resolve(const char* base,const char* href,char* out,int cap){
    int o=0; auto put=[&](char c){ if(o<cap-1) out[o++]=c; };
    while(*href==' ') href++;
    if(!*href||href[0]=='#') return false;
    const char* h=href; bool abs=(h[0]=='h'&&h[1]=='t'&&h[2]=='t'&&h[3]=='p');
    if(abs){ for(;*h;h++) put(*h); out[o]=0; return true; }
    { const char* c=h; while(*c&&*c!=':'&&*c!='/'&&*c!='?') c++; if(*c==':') return false; } /* mailto:, javascript: ... */
    ParsedURL b; if(!parse_url(base,b)) return false;
    const char* z=b.tls?"https:":"http:"; for(;*z;z++) put(*z);
    if(h[0]=='/'&&h[1]=='/'){ for(;*h;h++) put(*h); out[o]=0; return true; }
    put('/'); put('/'); for(int k=0;b.host[k];k++) put(b.host[k]);
    if(b.port!=(b.tls?443:80)){ put(':'); char dg[6]; int dn=0,v=b.port; do{ dg[dn++]=(char)('0'+v%10); v/=10; }while(v&&dn<5); while(dn) put(dg[--dn]); }
    char path[512]; int pn=0;
    if(h[0]=='/'){ for(;*h&&pn<500;h++) path[pn++]=*h; }
    else {
        int last=0; for(int k=0;b.path[k]&&b.path[k]!='?';k++) if(b.path[k]=='/') last=k;
        for(int k=0;k<=last&&pn<500;k++) path[pn++]=b.path[k];
        if(h[0]=='?'){ pn=0; for(int k=0;b.path[k]&&b.path[k]!='?'&&pn<500;k++) path[pn++]=b.path[k]; }
        for(;*h&&pn<500;h++) path[pn++]=*h;
    }
    path[pn]=0;
    /* drop #fragment, collapse ./ and ../ in the path part */
    char norm[512]; int nn=0; int i=0; bool inq=false;
    while(path[i]){
        if(path[i]=='#') break;
        if(path[i]=='?') inq=true;
        if(!inq&&path[i]=='/'&&path[i+1]=='.'&&path[i+2]=='/'){ i+=2; continue; }
        if(!inq&&path[i]=='/'&&path[i+1]=='.'&&path[i+2]=='.'&&(path[i+3]=='/'||!path[i+3])){
            if(nn>0) nn--; while(nn>0&&norm[nn-1]!='/') nn--; if(nn>0) nn--; i+=3; if(!path[i]) norm[nn++]='/'; continue; }
        norm[nn++]=path[i++]; if(nn>=510) break;
    }
    norm[nn]=0; if(!nn){ norm[0]='/'; norm[1]=0; }
    for(int k=0;norm[k];k++) put(norm[k]);
    out[o]=0; return true;
}
static int g_lh_fetches=0;
static int lh_fetch(const char* url,const char* base,char* out,int cap,char* newbase,int ncap){
    char abs[600]; if(!lh_resolve(base,url,abs,sizeof abs)) return -1;
    if(++g_lh_fetches>8) return -1;
    serial_log("[engine] fetch css"); serial_log(abs);
    HTTPResponse r=http_get(abs,g_tcp_conn); if(!r.ok||r.status!=200||r.body_len<=0) return -1;
    int n=r.body_len<cap?r.body_len:cap; for(int i=0;i<n;i++) out[i]=r.body[i]; out[n<cap?n:cap-1]=0;
    int k=0; for(;abs[k]&&k<ncap-1;k++) newbase[k]=abs[k]; newbase[k]=0; return n;
}
static void lh_logf(const char* s){ serial_log(s); }
static const LhOps g_lh_ops={lh_text_w,lh_font_h,lh_text,lh_rect,lh_setclip,lh_load_img,lh_img_size,lh_img,lh_fetch,lh_logf};

static void lh_boot_selftest(){
    static const char* html="<html><head><title>T</title><style>p{margin:4px}.a{color:red}</style></head><body><h1>Hello</h1><p class=a>Some <b>bold</b> text that should wrap across several lines when the width is small enough to force it.</p><ul><li>one<li>two</ul><a href='/x'>link</a></body></html>";
    LhPage* p=lh_open(html,"http://t/",300,400,&g_lh_ops);
    char b[64]; if(!p){ serial_log("[engine] selftest: open FAILED"); return; }
    int h=lh_height(p); int n=0; b[n++]='['; const char* t="engine] selftest height="; while(*t) b[n++]=*t++;
    char d[12]; int k=0; int v=h; if(v==0) d[k++]='0'; while(v>0){ d[k++]='0'+v%10; v/=10; } while(k) b[n++]=d[--k]; b[n]=0; serial_log(b);
    lh_close(p); { char q[40]="[engine] boot heap bytes="; int n=25; unsigned long v=rt_boot_used(); char d2[12]; int k2=0; if(!v) d2[k2++]='0'; while(v){ d2[k2++]=(char)('0'+v%10); v/=10; } while(k2) q[n++]=d2[--k2]; q[n]=0; serial_log(q); }
    serial_log(rt_heap_used()?"[engine] heap in use after close (cache ok)":"[engine] heap clean");
}
