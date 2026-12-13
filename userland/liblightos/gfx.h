/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_GFX_H
#define LIGHTOS_GFX_H
/* Tiny software-rendering helpers for apps that draw into their own window
 * surface (a w*h array of 0x00RRGGBB pixels from lightos_win_create()). */
#include "syscall.h"
#include "../../font_aa.h"   /* the same anti-aliased font the kernel uses (only scale-1 ASCII is kept by the linker) */

typedef struct { unsigned int* px; int w, h; } lo_surface;

static inline lo_surface lo_window(int w,int h,const char* title){
    lo_surface s; s.px=lightos_win_create(w,h,title); s.w=w; s.h=h; return s;
}
static inline void lo_pixel(lo_surface* s,int x,int y,unsigned int c){
    if((unsigned)x<(unsigned)s->w && (unsigned)y<(unsigned)s->h) s->px[y*s->w+x]=c;
}
static inline void lo_rect(lo_surface* s,int x,int y,int w,int h,unsigned int c){
    int x0=x<0?0:x, y0=y<0?0:y, x1=x+w>s->w?s->w:x+w, y1=y+h>s->h?s->h:y+h;
    for(int j=y0;j<y1;j++) for(int i=x0;i<x1;i++) s->px[j*s->w+i]=c;
}
static inline void lo_frame(lo_surface* s,int x,int y,int w,int h,unsigned int c){
    lo_rect(s,x,y,w,1,c); lo_rect(s,x,y+h-1,w,1,c);
    lo_rect(s,x,y,1,h,c); lo_rect(s,x+w-1,y,1,h,c);
}
static inline void lo_line(lo_surface* s,int x0,int y0,int x1,int y1,unsigned int c){
    int dx=x1>x0?x1-x0:x0-x1;
    int dy=-(y1>y0?y1-y0:y0-y1);
    int sx=x0<x1?1:-1, sy=y0<y1?1:-1, err=dx+dy;
    for(;;){
        lo_pixel(s,x0,y0,c);
        if(x0==x1&&y0==y1) break;
        int e2=2*err;
        if(e2>=dy){ err+=dy; x0+=sx; }
        if(e2<=dx){ err+=dx; y0+=sy; }
    }
}
static inline void lo_char(lo_surface* s,int x,int y,int ch,unsigned int c){
    if(ch<0x20||ch>0x7E) ch='?';
    const unsigned char* g=font_aa1+(ch-0x20)*FONT_AA1_BYTES;
    int y0=y-5;                                    /* baseline at y+9, like the kernel's DrawCharCP */
    for(int r=0;r<FONT_AA1_H;r++){
        int py=y0+r; if((unsigned)py>=(unsigned)s->h) continue;
        for(int k=0;k<FONT_AA1_W;k++){
            int i=r*FONT_AA1_W+k; unsigned char byte=g[i>>1];
            int a=(i&1)?(byte&15):(byte>>4);
            int px=x+k; if(!a || (unsigned)px>=(unsigned)s->w) continue;
            unsigned int* d=&s->px[py*s->w+px];
            if(a>=15){ *d=c; continue; }
            unsigned int al=(unsigned)a*17u, o=*d;
            *d=((((o>>16&255u)*(255u-al)+(c>>16&255u)*al+127u)/255u)<<16)|
               ((((o>>8&255u)*(255u-al)+(c>>8&255u)*al+127u)/255u)<<8)|
                (((o&255u)*(255u-al)+(c&255u)*al+127u)/255u);
        }
    }
}
static inline int lo_strlen(const char* t){ int n=0; while(t[n]) n++; return n; }
static inline void lo_text(lo_surface* s,int x,int y,const char* t,unsigned int c){
    for(int i=0;t[i];i++) lo_char(s,x+i*9,y,(unsigned char)t[i],c);
}
static inline void lo_text_center(lo_surface* s,int cx,int y,const char* t,unsigned int c){
    lo_text(s,cx-lo_strlen(t)*9/2,y,t,c);
}
/* Decimal formatting without libc. Returns length. */
static inline int lo_itoa(long v,char* out){
    char tmp[24]; int n=0, neg=v<0; unsigned long u=neg?(unsigned long)(-v):(unsigned long)v;
    do{ tmp[n++]=(char)('0'+u%10); u/=10; }while(u);
    int len=0; if(neg) out[len++]='-';
    while(n) out[len++]=tmp[--n];
    out[len]=0; return len;
}
#endif
