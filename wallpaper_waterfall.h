/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef WALLPAPER_WATERFALL_H
#define WALLPAPER_WATERFALL_H
/*
 * wallpaper_waterfall.h — animated waterfall wallpaper (g_wallpaper == 5)
 * ============================================================================
 * A fully procedural scene: no image files, everything is generated from
 * integer maths and a small hash function, so the result is identical on every
 * boot and costs no disk space.
 *
 *   static layer  (rendered ONCE into g_wf_cache, then memcpy'd each frame)
 *       sky + sun glow, two hazy mountain ridges, a textured rock cliff with
 *       moss, conifers on top, the pool, shoreline, foreground boulders, title
 *   animated layer (every frame, driven by g_anim_ms)
 *       falling water (two layers of streaks at different speeds per column
 *       group), foam lip, drifting mist at the base, rising spray, ripples that
 *       spread across the pool, sparkling glints, light shimmer under the fall
 *
 * The animation clock is wall-clock milliseconds (g_anim_ms, from the 200 Hz
 * timer), so speed does not depend on how often the screen is redrawn.
 */
#include "graphics.h"

extern uint32_t g_anim_ms;
extern "C" void* memcpy(void* dst,const void* src,unsigned long n) noexcept;

#define WF_CX    (SW*52/100)     /* centre of the fall */
#define WF_TOP   (SH*27/100)     /* lip of the cliff */
#define WF_BASE  (SH*72/100)     /* where the water meets the pool */

static uint32_t g_wf_cache[SW*SH];
static bool     g_wf_cache_ok=false;

/* ── small helpers ─────────────────────────────────────────────────────── */
static inline uint32_t wf_hash(uint32_t x){
    x^=x>>16; x*=0x7FEB352Du; x^=x>>15; x*=0x846CA68Bu; x^=x>>16; return x;
}
/* Smooth 1-D value noise, 0..255, feature size `cell` pixels. */
static inline int wf_noise(int x,uint32_t seed,int cell){
    int i=x/cell, f=x%cell;
    int a=(int)(wf_hash((uint32_t)i*0x9E3779B1u^seed)&255);
    int b=(int)(wf_hash((uint32_t)(i+1)*0x9E3779B1u^seed)&255);
    int t=f*256/cell; t=t*t*(768-2*t)/(256*256);          /* smoothstep */
    return a+(b-a)*t/256;
}
static inline int wf_isqrt(int n){
    if(n<=0) return 0;
    int x=n, y=(x+1)>>1;
    while(y<x){ x=y; y=(x+n/x)>>1; }
    return x;
}
static inline int wf_tri(int v,int period){            /* triangle wave 0..period/2 */
    int p=v%period; if(p<0) p+=period;
    return p<period/2?p:period-p;
}
static inline int wf_abs(int v){ return v<0?-v:v; }

static inline void wf_px(int x,int y,uint32_t c){
    if((unsigned)x<SW && (unsigned)y<SH) backbuffer[y*SW+x]=c;
}
static inline void wf_fill(int x,int y,int w,int h,uint32_t c){
    int x0=x<0?0:x, x1=x+w>(int)SW?(int)SW:x+w;
    int y0=y<0?0:y, y1=y+h>(int)SH?(int)SH:y+h;
    for(int j=y0;j<y1;j++){
        uint32_t* p=&backbuffer[j*SW];
        for(int i=x0;i<x1;i++) p[i]=c;
    }
}
/* Blend colour c over the pixel; a = 0..256. */
static inline void wf_blend(int x,int y,uint32_t c,int a){
    if((unsigned)x>=SW || (unsigned)y>=SH || a<=0) return;
    if(a>256) a=256;
    uint32_t d=backbuffer[y*SW+x];
    int dr=(d>>16)&255, dg=(d>>8)&255, db=d&255;
    int cr=(c>>16)&255, cg=(c>>8)&255, cb=c&255;
    backbuffer[y*SW+x]=((uint32_t)(dr+(((cr-dr)*a)>>8))<<16)|
                       ((uint32_t)(dg+(((cg-dg)*a)>>8))<<8)|
                        (uint32_t)(db+(((cb-db)*a)>>8));
}
static inline uint32_t wf_rgb(int r,int g,int b){
    return ((uint32_t)ClampU8(r)<<16)|((uint32_t)ClampU8(g)<<8)|(uint32_t)ClampU8(b);
}

/* Half-width of the fall at row y: narrow lip, wider at the base, ragged edge. */
static inline int wf_hw(int y){
    int h=62+(y-WF_TOP)*30/(WF_BASE-WF_TOP);
    return h+(int)(wf_hash((uint32_t)(y>>2)*131u+7u)&7)-3;
}
/* Top edge of the cliff at column x. */
static inline int wf_cliff_top(int x){
    return WF_TOP-11+wf_noise(x,0x33u,70)*16/256+wf_noise(x,0x34u,19)*5/256;
}

/* Lit, textured ellipse (boulders). */
static void wf_boulder(int cx,int cy,int rx,int ry,uint32_t seed){
    for(int dy=-ry;dy<=ry;dy++){
        int half=rx*wf_isqrt(ry*ry-dy*dy)/ry;
        for(int dx=-half;dx<=half;dx++){
            int lit=52-dx*38/rx-dy*38/ry;                 /* light from upper-left */
            int n=(int)(wf_hash(seed+(uint32_t)((cx+dx)>>1)*31u+(uint32_t)((cy+dy)>>1)*977u)&15)-8;
            int edge=(ry-wf_abs(dy))*100/ry; if(edge>30) edge=30;   /* darker rim */
            int v=lit*edge/30; if(v<0) v=0; if(v>100) v=100;
            wf_px(cx+dx,cy+dy,wf_rgb(0x1C+v*0x4C/100+n,0x19+v*0x46/100+n,0x16+v*0x3C/100+n));
        }
    }
}

/* A conifer: stacked triangle with a soft vertical gradient and speckle. */
static void wf_tree(int x,int ybase,int h,uint32_t seed){
    int w=h*38/100;
    wf_fill(x-1,ybase-6,3,8,0x2A1C10);
    for(int ly=0;ly<h;ly++){
        int tier=(ly*5/h);                               /* 5 tiers give the layered look */
        int tw=(ly%(h/5+1))*w/(h/5+1)/2+ (tier*w/10) + 1;
        if(tw>w) tw=w;
        int y=ybase-h+ly;
        for(int dx=-tw;dx<=tw;dx++){
            int n=(int)(wf_hash(seed+(uint32_t)(x+dx)*17u+(uint32_t)y*131u)&15);
            int sh=ly*100/h + (dx*40)/(tw+1)*(-1);       /* lighter on the left */
            uint32_t c=LerpColor(0x1B5A2C,0x0A2414,sh<0?0:(sh>100?100:sh),100);
            wf_px(x+dx,y,LerpColor(c,0x3E8A4C,n>12?30:0,100));
        }
    }
}

/* ── static scene ──────────────────────────────────────────────────────── */
static void wf_render_static(){
    const int BASE=WF_BASE;

    /* sky */
    for(int y=0;y<BASE;y++) wf_fill(0,y,SW,1,LerpColor(0x2C74B8,0xBBE0F0,y,BASE));
    /* soft sun glow, upper left */
    { int gx=SW*20/100, gy=SH*12/100, gr=250;
      for(int dy=-gr;dy<=gr;dy++){
          int half=wf_isqrt(gr*gr-dy*dy);
          for(int dx=-half;dx<=half;dx++){
              int d2=(dx*dx+dy*dy)*256/(gr*gr);
              int a=(256-d2); a=a*a/256*70/256;
              wf_blend(gx+dx,gy+dy,0xFFF4D0,a);
          }
      } }
    /* a few wispy clouds */
    for(int c=0;c<5;c++){
        int cx=(int)(wf_hash(0xC10Du+(uint32_t)c)%SW), cy=30+(int)(wf_hash(0xC20Du+(uint32_t)c)%110);
        int cw=70+(int)(wf_hash(0xC30Du+(uint32_t)c)%80);
        for(int dy=-9;dy<=9;dy++){
            int half=cw*wf_isqrt(81-dy*dy)/9;
            if(half<1) continue;                         /* tip rows would divide by zero below */
            for(int dx=-half;dx<=half;dx++){
                int a=(half-wf_abs(dx))*60/half*(10-wf_abs(dy))/10;
                wf_blend(cx+dx,cy+dy,0xFFFFFF,a);
            }
        }
    }

    /* far mountains (two hazy ridges) */
    for(int x=0;x<(int)SW;x++){
        int r1=WF_TOP-4-(wf_noise(x,0x11u,170)*120/256+wf_noise(x,0x12u,48)*26/256);
        for(int y=r1;y<BASE;y++)
            wf_px(x,y,LerpColor(0x9BC0D8,0xB2D2E2,y-r1,BASE-r1));
        wf_blend(x,r1,0xFFFFFF,70);                      /* lit ridgeline */
    }
    for(int x=0;x<(int)SW;x++){
        int r2=WF_TOP+26-(wf_noise(x+300,0x21u,120)*88/256+wf_noise(x,0x22u,34)*22/256);
        for(int y=r2;y<BASE;y++)
            wf_px(x,y,LerpColor(0x5F90A6,0x7FAAB8,y-r2,BASE-r2));
        wf_blend(x,r2,0xD8F0F8,60);
    }

    /* rock cliff */
    for(int x=0;x<(int)SW;x++){
        int ct=wf_cliff_top(x);
        int colv=(int)(wf_hash((uint32_t)(x>>2)*733u+11u)&15)-8;       /* vertical striations */
        int lit=10-x*20/SW;                                            /* lit from the left */
        for(int y=ct;y<BASE;y++){
            int depth=(y-ct)*100/(BASE-ct);
            int strata=(int)(wf_hash((uint32_t)(y/7)*911u+5u)&15)-8;   /* horizontal layers */
            int fine=(int)(wf_hash((uint32_t)x*7919u+(uint32_t)y*104729u)&7)-4;
            int k=100-depth*34/100;
            int r=(0x5E + strata+colv+lit+fine)*k/100;
            int g=(0x50+strata+colv+lit+fine)*k/100;
            int b=(0x44+strata+colv+lit+fine)*k/100;
            uint32_t c=wf_rgb(r,g,b);
            /* moss near the top and in damp patches */
            int mossy=(y-ct<46)&&((wf_hash((uint32_t)(x>>1)*17u+(uint32_t)(y>>1)*31u)&7)<3+(46-(y-ct))/14);
            if(mossy) c=LerpColor(c,0x3F7030,55,100);
            wf_px(x,y,c);
        }
    }
    /* wet dark rock behind the water, and the cut where it spills over */
    for(int y=WF_TOP-8;y<BASE;y++){
        int hw=wf_hw(y)+9;
        for(int x=WF_CX-hw;x<WF_CX+hw;x++){
            int d=wf_abs(x-WF_CX)*100/hw;
            wf_px(x,y,LerpColor(0x1A2626,0x33423F,d,100));
        }
    }
    /* trees on top of the cliff */
    for(int i=0;i<22;i++){
        int tx=(int)(wf_hash(0x7E00u+(uint32_t)i)%SW);
        if(wf_abs(tx-WF_CX)<wf_hw(WF_TOP)+34) continue;
        int h=44+(int)(wf_hash(0x7F00u+(uint32_t)i)%64);
        wf_tree(tx,wf_cliff_top(tx)+6,h,0x1000u+(uint32_t)i*77u);
    }
    /* shrub line right on the edge */
    for(int x=0;x<(int)SW;x+=5){
        if(wf_abs(x-WF_CX)<wf_hw(WF_TOP)+14) continue;
        int ct=wf_cliff_top(x);
        int r=4+(int)(wf_hash((uint32_t)x*13u)&5);
        for(int dy=-r;dy<=r;dy++){
            int half=wf_isqrt(r*r-dy*dy);
            for(int dx=-half;dx<=half;dx++){
                int n=(int)(wf_hash((uint32_t)(x+dx)*19u+(uint32_t)(ct+dy)*53u)&15);
                wf_px(x+dx,ct+dy+2,LerpColor(0x1F5A2A,0x4C9A56,dy+r>r?20:60+n*3,100));
            }
        }
    }

    /* pool */
    for(int y=BASE;y<(int)SH;y++) wf_fill(0,y,SW,1,LerpColor(0x2F95A8,0x08303E,y-BASE,SH-BASE));
    /* rocky shoreline just under the cliff */
    for(int x=0;x<(int)SW;x++){
        int sy=BASE-2+(int)(wf_hash((uint32_t)(x>>2)*251u)&3);
        for(int y=sy-3;y<=sy+3;y++){
            int n=(int)(wf_hash((uint32_t)x*5u+(uint32_t)y*97u)&15);
            wf_px(x,y,wf_rgb(0x20+n,0x1E + n,0x1B+n));
        }
    }
    /* foreground boulders */
    wf_boulder(70,SH-58,170,78,0xB001u);
    wf_boulder(SW-96,SH-40,200,90,0xB002u);
    wf_boulder(SW*30/100,SH-14,120,46,0xB003u);
    wf_boulder(SW*72/100+20,BASE+70,64,26,0xB004u);
    wf_boulder(SW*12/100+30,BASE+52,54,22,0xB005u);
    /* ferns arching out of the foreground rocks */
    for(int i=0;i<26;i++){
        int side=i&1;
        int bx=side?(int)SW-40-(int)(wf_hash(0xFE00u+(uint32_t)i)%190):30+(int)(wf_hash(0xFE00u+(uint32_t)i)%170);
        int by=SH-90-(int)(wf_hash(0xFF00u+(uint32_t)i)%70);
        int len=46+(int)(wf_hash(0xFD00u+(uint32_t)i)%50);
        int dirx=(side?-1:1)*(10+(int)(wf_hash(0xFC00u+(uint32_t)i)%32));
        for(int s=0;s<len;s++){
            int px=bx+dirx*s/len+ (s*s/len)*(side?-1:1)/3;
            int py=by-s+ s*s/(len*2);
            uint32_t c=LerpColor(0x1A5A2A,0x58B060,s,len);
            wf_fill(px,py,2,2,c);
            if(s>8 && (s&3)==0){                          /* leaflets */
                wf_fill(px-4,py+2,4,1,c); wf_fill(px+2,py+2,4,1,c);
            }
        }
    }
    DrawScaledTextWP("Lightvien Wave",SW/2-14*9*2/2,20,2,LerpColor(0x4C86BE,0xEAF6FF,62,100));

    memcpy(g_wf_cache,backbuffer,sizeof(g_wf_cache));
    g_wf_cache_ok=true;
}

/* ── animated layer ────────────────────────────────────────────────────── */
static void wf_draw_frame(){
    if(!g_wf_cache_ok) wf_render_static();
    else memcpy(backbuffer,g_wf_cache,sizeof(g_wf_cache));

    const int T=(int)(g_anim_ms&0x3FFFFFFF);
    const uint64_t T64=g_anim_ms;
    const int BASE=WF_BASE, CX=WF_CX;

    /* --- the falling water ------------------------------------------------ */
    for(int y=WF_TOP-3;y<BASE+2;y+=2){
        int hw=wf_hw(y);
        int yf=(y-WF_TOP)*100/(BASE-WF_TOP); if(yf<0) yf=0; if(yf>100) yf=100;
        uint32_t body=LerpColor(0xC6E6F4,0xE2F4FA,yf,100);
        for(int x=CX-hw;x<CX+hw;x+=3){
            int g=x/3;
            uint32_t hh=wf_hash((uint32_t)g*2246822519u+3u);
            /* layer 1: broad streaks (blocks 5 px tall), 300-500 px/s */
            int sc1=(int)((T64*(uint64_t)(300+(hh&127)*2)/1000)%262144u);
            int v1=(int)(wf_hash((uint32_t)g*977u+(uint32_t)((y+262144-sc1)/5))&255);
            /* layer 2: fine fast spray streaks, 520-720 px/s */
            int sc2=(int)((T64*(uint64_t)(520+((hh>>8)&127)*2)/1000)%262144u);
            int v2=(int)(wf_hash((uint32_t)(g+4001)*613u+(uint32_t)((y+262144-sc2)/3))&255);
            uint32_t c=body;
            if(v1>170)      c=LerpColor(c,0xFFFFFF,(v1-170)*72/85,100);
            else if(v1<75)  c=LerpColor(c,0x72B4D0,(75-v1)*58/75,100);
            if(v2>205)      c=LerpColor(c,0xFFFFFF,(v2-205)*60/50,100);
            /* depth: water at the edges is thinner and more translucent/darker */
            int e=wf_abs(x-CX)*100/hw;
            if(e>66) c=LerpColor(c,0x6FB0C8,(e-66)*62/34,100);
            wf_fill(x,y,3,2,c);
        }
    }
    /* foam lip where the water leaves the ledge */
    for(int y=WF_TOP-5;y<WF_TOP+7;y++){
        int a=(y<WF_TOP+1)?(y-(WF_TOP-5))*40:(WF_TOP+7-y)*30;
        int hw=wf_hw(y);
        for(int x=CX-hw;x<CX+hw;x++)
            wf_blend(x,y,0xFFFFFF,a*(6+(int)(wf_hash((uint32_t)x*3u+(uint32_t)(T/90))&3))/8);
    }

    /* --- pool: light shimmer right under the fall ------------------------- */
    for(int y=BASE+12;y<BASE+150;y+=2){
        int fade=(150-(y-BASE))*60/150;
        for(int x=CX-96;x<CX+96;x+=3){
            int v=(int)(wf_hash((uint32_t)(x/3)*57u+(uint32_t)((y*3+(int)(T64/7))/5))&255);
            if(v>150){
                int a=fade*(v-150)/105;
                for(int dx=0;dx<3;dx++){ wf_blend(x+dx,y,0xDDF6FA,a); wf_blend(x+dx,y+1,0xDDF6FA,a); }
            }
        }
    }
    /* ripples spreading from the impact point */
    { const int ICX=CX, ICY=BASE+24;
      for(int k=0;k<5;k++){
          int ph=(T/16+k*72)%360;                         /* 0..359 */
          int rx=18+ph*3/2, ry=rx*17/100+2;
          int a=(360-ph)*70/360;
          for(int dx=-rx;dx<=rx;dx++){
              int yy=ry*wf_isqrt(rx*rx-dx*dx)/(rx>0?rx:1);
              wf_blend(ICX+dx,ICY+yy,0xE6FAFF,a);
              wf_blend(ICX+dx,ICY+yy+1,0xE6FAFF,a/2);
          }
      } }
    /* sparkling glints on the pool */
    for(int i=0;i<90;i++){
        uint32_t h=wf_hash(0x6117u+(uint32_t)i*2654435761u);
        int gy=BASE+34+(int)(h%(uint32_t)(SH-BASE-44));
        int depth=gy-BASE;
        int gx=(int)(((h>>10)+(uint32_t)(T/70))%SW);
        int gw=5+depth/11;
        int p=wf_tri(T/5+(int)(h&511),512);               /* 0..256 */
        if(p>170){
            int a=(p-170)*190/86;
            for(int dx=0;dx<gw;dx++) wf_blend(gx+dx,gy,0xF2FFFF,a);
            for(int dx=gw/4;dx<gw*3/4;dx++) wf_blend(gx+dx,gy+1,0xBFEFF8,a/2);
        }
    }

    /* --- mist at the foot of the fall ------------------------------------- */
    for(int y=BASE-34;y<BASE+30;y++){
        int a=(32-wf_abs(y-(BASE-2)))*7/2; if(a<=0) continue;
        int reach=wf_hw(BASE)+64;
        for(int x=CX-reach;x<CX+reach;x++){
            int edge=(reach-wf_abs(x-CX))*256/reach;
            wf_blend(x,y,0xF2FBFF,a*edge/256*(150+(int)(wf_hash((uint32_t)(x>>3)*7u+(uint32_t)(T/130))&63))/256);
        }
    }
    for(int i=0;i<9;i++){
        int px=CX+((wf_tri(T/11+i*173,480)-120)*(1+i%3))/2;
        int py=BASE+6+(wf_tri(T/17+i*61,60)-15)-(i%3)*6;
        int rx=58+(i*11)%42, ry=20+(i*5)%12;
        for(int dy=-ry;dy<=ry;dy++){
            int half=rx*wf_isqrt(ry*ry-dy*dy)/ry;
            if(half<1) continue;
            int rowfade=(ry-wf_abs(dy))*256/ry;
            for(int dx=-half;dx<=half;dx++){
                int a=(half-wf_abs(dx))*256/half*rowfade/256*52/256;
                wf_blend(px+dx,py+dy,0xFFFFFF,a);
            }
        }
    }
    /* --- spray particles rising from the impact --------------------------- */
    for(int i=0;i<56;i++){
        uint32_t h=wf_hash(0x5B2Au+(uint32_t)i*40503u);
        int life=900+(int)(h&511);
        int u=(T+(int)((h>>9)&1023))%life;
        int hwb=wf_hw(BASE);
        int sx=CX+(int)((h>>12)%(uint32_t)(hwb*2))-hwb+((u*((int)((h>>5)&63)-31))/700);
        int sy=BASE-u*(34+(int)((h>>3)&31))/life*2+ (u*u)/(life*20);
        int a=(life-u)*210/life;
        wf_blend(sx,sy,0xFFFFFF,a); wf_blend(sx+1,sy,0xFFFFFF,a/2);
        wf_blend(sx,sy+1,0xFFFFFF,a/2);
    }
}

#endif
