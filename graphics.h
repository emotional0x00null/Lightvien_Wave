/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef GRAPHICS_H
#define GRAPHICS_H

#include "shared.h"
#include "font_aa.h"

extern uint32_t* backbuffer;

/* ────────────────────────────────────────
   Temel piksel yazma
   ──────────────────────────────────────── */
static inline void PutPixel(int x, int y, uint32_t color) {
    if ((unsigned)x < SW && (unsigned)y < SH)
        backbuffer[y * SW + x] = color;
}

/* apps/png.h'nin png_decode()'u artık gerçek alfa kanalını 0xAARRGGBB
 * olarak paketliyor (bkz. o dosyadaki yorum: önceden şeffaflık her zaman
 * BEYAZA karıştırılıp alfa atılıyordu). Bu fonksiyon, o paketlenmiş rengi
 * backbuffer'da O AN ZATEN NE VARSA onun üzerine doğru şekilde harmanlar
 * ("src over dst") — yani ikonlar/görüntüler artık GERÇEKTEN şeffaf
 * görünüyor (altlarındaki duvar kağıdı/kutu rengi ne ise onunla karışıyor),
 * sabit bir beyaza değil. alfa=255 ve alfa=0 için hızlı yol var. */
static inline void PutPixelAlpha(int x, int y, uint32_t argb) {
    if ((unsigned)x >= SW || (unsigned)y >= SH) return;
    uint32_t a = (argb>>24)&0xFF;
    if (a==0) return;
    if (a==255) { backbuffer[y*SW+x] = argb & 0xFFFFFF; return; }
    uint32_t sr=(argb>>16)&0xFF, sg=(argb>>8)&0xFF, sb=argb&0xFF;
    uint32_t dst = backbuffer[y*SW+x];
    uint32_t dr=(dst>>16)&0xFF, dg=(dst>>8)&0xFF, db=dst&0xFF;
    uint32_t rr=(sr*a+dr*(255-a))/255;
    uint32_t gg=(sg*a+dg*(255-a))/255;
    uint32_t bb=(sb*a+db*(255-a))/255;
    backbuffer[y*SW+x]=(rr<<16)|(gg<<8)|bb;
}

/* ────────────────────────────────────────
   Renk aritmetiği
   ──────────────────────────────────────── */
static inline uint8_t ClampU8(int v) {
    return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

/* Doğrusal interpolasyon */
static inline uint32_t LerpColor(uint32_t a, uint32_t b, int t, int max) {
    if (max <= 0) return a;
    int ar = (a>>16)&0xFF, ag = (a>>8)&0xFF, ab = a&0xFF;
    int br = (b>>16)&0xFF, bg = (b>>8)&0xFF, bb = b&0xFF;
    return ((uint32_t)ClampU8(ar+(br-ar)*t/max) << 16) |
           ((uint32_t)ClampU8(ag+(bg-ag)*t/max) <<  8) |
           (uint32_t)ClampU8(ab+(bb-ab)*t/max);
}

/* Rengi koyulaştır / açar */
static inline uint32_t DimColor(uint32_t c, int pct) {  /* pct 0-100 */
    return LerpColor(0x000000, c, pct, 100);
}
static inline uint32_t BrightColor(uint32_t c, int pct) { /* pct 100-200 */
    return LerpColor(c, 0xFFFFFF, pct-100, 100);
}

/* ────────────────────────────────────────
   Çizim fonksiyonları
   ──────────────────────────────────────── */
static void DrawRect(int x, int y, int w, int h, uint32_t color) {
    for (int i = 0; i < h; i++)
        for (int j = 0; j < w; j++)
            PutPixel(x+j, y+i, color);
}

/* ────────────────────────────────────────
   UI zaman / durum (shell.cpp tanımlar)
   ──────────────────────────────────────── */
extern uint32_t ui_now_ms();          /* 5 ms çözünürlüklü, taze zaman damgası */
extern bool     g_ui_busy;            /* true -> animasyon sürüyor, ana döngü kare kare yeniden çizsin */
extern uint32_t g_fade_buf[];         /* SW*SH: sahne anlık görüntüsü (fade / cam panel) */
extern uint32_t g_blur_buf[];
extern uint32_t g_glass_buf[];        /* SW*64: başlık çubuğu cam şeridi için geçici alan */         /* SW*SH: bulanık arka plan önbelleği */

/* ────────────────────────────────────────
   Anti-aliased (kenar yumuşatmalı) şekiller
   ────────────────────────────────────────
   Eski DrawRoundRect köşeleri tam-piksel merdiven olarak çiziyordu — "pixelly"
   görünümün ana nedeni buydu. Artık köşe pikselleri 4x4 alt-örnekleme ile
   kapsama (coverage) hesaplanıp altındaki piksellerle harmanlanıyor. */
static inline void BlendRGB(int x,int y,uint32_t rgb,int a){      /* a: 0..255 */
    if((unsigned)x>=SW||(unsigned)y>=SH||a<=0) return;
    uint32_t* d=&backbuffer[y*SW+x];
    if(a>=255){ *d=rgb&0xFFFFFF; return; }
    uint32_t dst=*d;
    uint32_t rb=((rgb&0xFF00FF)*(uint32_t)a + (dst&0xFF00FF)*(uint32_t)(255-a) + 0x800080u);
    uint32_t g =((rgb&0x00FF00)*(uint32_t)a + (dst&0x00FF00)*(uint32_t)(255-a) + 0x008000u);
    rb=((rb + ((rb>>8)&0x00FF00FFu))>>8)&0x00FF00FFu;
    g =((g  + ((g >>8)&0x0000FF00u))>>8)&0x0000FF00u;
    *d=rb|g;
}
static inline void FillSpanA(int x,int y,int w,uint32_t c,int a){
    if(a<=0||w<=0||(unsigned)y>=SH) return;
    if(x<0){ w+=x; x=0; } if(x+w>(int)SW) w=(int)SW-x;
    if(w<=0) return;
    uint32_t* d=&backbuffer[y*SW+x];
    if(a>=255){ for(int i=0;i<w;i++) d[i]=c&0xFFFFFF; return; }
    for(int i=0;i<w;i++) BlendRGB(x+i,y,c,a);
}
static inline void FillRectA(int x,int y,int w,int h,uint32_t c,int a){
    for(int j=0;j<h;j++) FillSpanA(x,y+j,w,c,a);
}

/* Piksel (sol-üst köşesi çember merkezine dx,dy px uzaklıkta) için çember
 * kapsaması, 0..16. */
static inline int CircleCov16(int dx,int dy,int r){
    int cx8=dx*8+4, cy8=dy*8+4, R8=r*8;
    int d2=cx8*cx8+cy8*cy8;
    int lo=R8-6, hi=R8+6;
    if(lo>0 && d2<=lo*lo) return 16;
    if(d2>=hi*hi) return 0;
    int n=0, R2=R8*R8;
    for(int sy=0;sy<4;sy++){ int Y=dy*8+2*sy+1;
        for(int sx=0;sx<4;sx++){ int X=dx*8+2*sx+1; if(X*X+Y*Y<=R2) n++; } }
    return n;
}

/* Alfa destekli, kenarı yumuşatılmış dolu yuvarlak dikdörtgen. */
static void RoundRectFillA(int x,int y,int w,int h,int radius,uint32_t color,int alpha){
    if(w<=0||h<=0||alpha<=0) return;
    if(radius<0) radius=0;
    int maxr=(w<h?w:h)/2; if(radius>maxr) radius=maxr;
    if(radius==0){ FillRectA(x,y,w,h,color,alpha); return; }
    int r=radius;
    FillRectA(x,y+r,w,h-2*r,color,alpha);                 /* orta bant */
    for(int j=0;j<r;j++){
        int dy=j-r;
        int full_from=r;                                   /* bu sütundan sonrası tam dolu */
        for(int i=0;i<r;i++){
            int c=CircleCov16(i-r,dy,r);
            if(c==16){ full_from=i; break; }
            if(c==0) continue;
            int a=(c*alpha)>>4;
            BlendRGB(x+i,y+j,color,a);          BlendRGB(x+w-1-i,y+j,color,a);
            BlendRGB(x+i,y+h-1-j,color,a);      BlendRGB(x+w-1-i,y+h-1-j,color,a);
        }
        int w2=w-2*full_from;
        if(w2>0){ FillSpanA(x+full_from,y+j,w2,color,alpha); FillSpanA(x+full_from,y+h-1-j,w2,color,alpha); }
    }
}

/* Köşeleri yuvarlatılmış, kenarı yumuşatılmış temel yüzey çizimi. */
static void DrawRoundRect(int x,int y,int w,int h,int radius,uint32_t color) {
    RoundRectFillA(x,y,w,h,radius,color,255);
}
static void DrawRoundRectA(int x,int y,int w,int h,int radius,uint32_t color,int alpha) {
    RoundRectFillA(x,y,w,h,radius,color,alpha);
}

static void RoundRectBorderA(int x,int y,int w,int h,int radius,uint32_t color,int alpha){
    if(w<=0||h<=0||alpha<=0) return;
    if(radius<0) radius=0;
    int maxr=(w<h?w:h)/2; if(radius>maxr) radius=maxr;
    if(radius==0){
        FillSpanA(x,y,w,color,alpha); FillSpanA(x,y+h-1,w,color,alpha);
        FillRectA(x,y+1,1,h-2,color,alpha); FillRectA(x+w-1,y+1,1,h-2,color,alpha); return;
    }
    int r=radius;
    FillSpanA(x+r,y,w-2*r,color,alpha);   FillSpanA(x+r,y+h-1,w-2*r,color,alpha);
    FillRectA(x,y+r,1,h-2*r,color,alpha); FillRectA(x+w-1,y+r,1,h-2*r,color,alpha);
    for(int j=0;j<r;j++){
        int dy=j-r;
        for(int i=0;i<r;i++){
            int c=CircleCov16(i-r,dy,r)-CircleCov16(i-r,dy,r-1);   /* dış çember - iç çember = 1px halka */
            if(c<=0) continue;
            int a=(c*alpha)>>4;
            BlendRGB(x+i,y+j,color,a);          BlendRGB(x+w-1-i,y+j,color,a);
            BlendRGB(x+i,y+h-1-j,color,a);      BlendRGB(x+w-1-i,y+h-1-j,color,a);
        }
    }
}
static void DrawRoundRectBorder(int x,int y,int w,int h,int radius,uint32_t color) {
    RoundRectBorderA(x,y,w,h,radius,color,255);
}

/* Kenarı yumuşatılmış dolu daire (merkez cx,cy; yarıçap r px). */
static void DrawDiscAA(int cx,int cy,int r,uint32_t color,int alpha){
    for(int dy=-r-1;dy<=r;dy++) for(int dx=-r-1;dx<=r;dx++){
        int c=CircleCov16(dx,dy,r); if(c) BlendRGB(cx+dx,cy+dy,color,(c*alpha)>>4);
    }
}

/* Yatay gradyan */
static void DrawGradientV(int x, int y, int w, int h, uint32_t top, uint32_t bot) {
    for (int i = 0; i < h; i++)
        DrawRect(x, y+i, w, 1, LerpColor(top, bot, i, h > 1 ? h-1 : 1));
}

/* Yatay gradyan (soldan sağa) */
static void DrawGradientH(int x, int y, int w, int h, uint32_t left, uint32_t right) {
    for (int j = 0; j < w; j++)
        DrawRect(x+j, y, 1, h, LerpColor(left, right, j, w > 1 ? w-1 : 1));
}

/* Köşeli kenarlık */
static void DrawRectBorder(int x, int y, int w, int h, uint32_t color) {
    DrawRect(x,     y,     w,  1, color);
    DrawRect(x,     y+h-1, w,  1, color);
    DrawRect(x,     y,     1,  h, color);
    DrawRect(x+w-1, y,     1,  h, color);
}

/* XP-style 3-D kenarlık: üst-sol açık, alt-sağ koyu */
static void DrawBevel(int x, int y, int w, int h, bool raised) {
    uint32_t hi = 0xFFFFFF, lo = 0x808080;
    if (!raised) { hi = 0x808080; lo = 0xFFFFFF; }
    DrawRect(x,     y,     w,  1, hi); /* üst */
    DrawRect(x,     y,     1,  h, hi); /* sol */
    DrawRect(x,     y+h-1, w,  1, lo); /* alt */
    DrawRect(x+w-1, y,     1,  h, lo); /* sağ */
    DrawRect(x+1,   y+1,   w-2,1, BrightColor(hi, 115)); /* iç üst */
    DrawRect(x+1,   y+1,   1, h-2,BrightColor(hi, 115)); /* iç sol */
}

/*
 * DrawSoftShadow — gerçek yumuşak (blur) gölge.
 *
 * Eskiden 10 adet üst üste binen sert dikdörtgen (merdiven görünümü) çiziliyordu
 * ve her kare için ~10x piksel işi yapıyordu. Şimdi kutu gölgesi ayrılabilir
 * (x * y) bir smoothstep profili olarak tek geçişte hesaplanıyor: pürüzsüz,
 * kenarsız ve çok daha ucuz.
 *   ox,oy  : gölge ofseti      blur : yarıçap (px)      maxA : en koyu alfa (0..255)
 */
static void DrawSoftShadow(int x,int y,int w,int h,int ox,int oy,int blur,int maxA){
    if(w<=0||h<=0||blur<=0||maxA<=0) return;
    static int fxb[SW+128], fyb[SH+128];
    int sx=x+ox, sy=y+oy;
    int x0=sx-blur, x1=sx+w+blur, y0=sy-blur, y1=sy+h+blur;
    int cx0=x0<0?0:x0, cx1=x1>(int)SW?(int)SW:x1;
    int cy0=y0<0?0:y0, cy1=y1>(int)(SH-40)?(int)(SH-40):y1;
    if(cx0>=cx1||cy0>=cy1) return;
    auto S=[&](int t)->int{ int u=(t+blur)*256/(2*blur); if(u<0)u=0; if(u>256)u=256; return (u*u*(768-2*u))>>16; };
    for(int px=cx0;px<cx1;px++){ int v=S(px-sx)-S(px-sx-w); fxb[px-cx0]=v<0?0:v; }
    for(int py=cy0;py<cy1;py++){ int v=S(py-sy)-S(py-sy-h); fyb[py-cy0]=v<0?0:v; }
    const int IN=6;                       /* pencere kendi pikselini çizer: iç alanı atla (köşe payı bırak) */
    for(int py=cy0;py<cy1;py++){
        int fy=fyb[py-cy0]; if(!fy) continue;
        int ya=maxA*fy;                   /* alfa * 256 */
        bool inner_row=(py>=y+IN && py<y+h-IN);
        for(int px=cx0;px<cx1;px++){
            if(inner_row && px>=x+IN && px<x+w-IN){ px=x+w-IN-1; continue; }
            int a=(ya*fxb[px-cx0])>>16;   /* 0..255 */
            if(a<=0) continue;
            uint32_t* d=&backbuffer[py*SW+px]; uint32_t p=*d;
            uint32_t k=256-(uint32_t)a;
            uint32_t rb=(((p&0xFF00FF)*k)>>8)&0xFF00FF;
            uint32_t g =(((p&0x00FF00)*k)>>8)&0x00FF00;
            *d=rb|g;
        }
    }
}

static void DrawRealShadow(int wx,int wy,int ww,int wh){ DrawSoftShadow(wx,wy,ww,wh,0,7,14,92); }

/* Eski isim — geriye dönük uyum için sarmalayıcı */
static void DrawShadow(int x, int y, int w, int h) {
    DrawRealShadow(x, y, w, h);
}

/* ────────────────────────────────────────
   Animasyon yardımcıları (hepsi tamsayı, 0..256 ölçeği)
   ──────────────────────────────────────── */
static inline int Ease256Out(int t){             /* easeOutCubic: hızlı başla, yumuşak dur */
    if(t<=0) return 0; if(t>=256) return 256;
    int u=256-t; return 256-((u*u*u)>>16);
}
static inline int Ease256InOut(int t){           /* smoothstep */
    if(t<=0) return 0; if(t>=256) return 256;
    return (t*t*(768-2*t))>>16;
}
static inline int Lerp256(int a,int b,int t){ return a+(((b-a)*t)>>8); }

/* ────────────────────────────────────────
   Sahne anlık görüntüsü + çapraz geçiş (fade) — pencere/menü açılışı için
   ────────────────────────────────────────
   FadeBegin: bölgeyi kaydet.  Sonra normal çiz.  FadeEnd: (kayıt) ile (çizilen)
   arasında alpha/256 oranında karıştır; radius>0 ise köşeleri yuvarlak maskele. */
static bool FadeClamp(int& x,int& y,int& w,int& h){
    if(x<0){ w+=x; x=0; } if(y<0){ h+=y; y=0; }
    if(x+w>(int)SW) w=(int)SW-x; if(y+h>(int)SH) h=(int)SH-y;
    return w>0&&h>0;
}
static void FadeBegin(uint32_t* buf,int x,int y,int w,int h){
    if(!FadeClamp(x,y,w,h)) return;
    for(int j=0;j<h;j++){
        const uint32_t* s=&backbuffer[(y+j)*SW+x]; uint32_t* d=&buf[j*w];
        for(int i=0;i<w;i++) d[i]=s[i];
    }
}
static inline uint32_t Mix256(uint32_t s,uint32_t d,uint32_t a){      /* a: 0..256 -> s*(256-a)+d*a */
    uint32_t rb=(((s&0xFF00FF)*(256-a)+(d&0xFF00FF)*a)>>8)&0xFF00FF;
    uint32_t g =(((s&0x00FF00)*(256-a)+(d&0x00FF00)*a)>>8)&0x00FF00;
    return rb|g;
}
/* x,y,w,h FadeBegin'e verilenle AYNI olmalı (kırpma da aynı yapılır). */
static void FadeEnd(uint32_t* buf,int x,int y,int w,int h,int radius,int alpha){
    const int fx=x, fy=y, fw=w, fh=h;                 /* kırpılmamış bölge */
    if(!FadeClamp(x,y,w,h)) return;
    if(alpha>256) alpha=256; if(alpha<0) alpha=0;
    int r=radius, m=(fw<fh?fw:fh)/2; if(r>m) r=m; if(r<0) r=0;
    for(int j=0;j<h;j++){
        uint32_t* d=&backbuffer[(y+j)*SW+x]; const uint32_t* s=&buf[j*w];
        int gj=(y+j)-fy;
        int cj=-1; if(r>0){ if(gj<r) cj=gj; else if(gj>=fh-r) cj=fh-1-gj; }
        for(int i=0;i<w;i++){
            int a=alpha;
            if(cj>=0){
                int gi=(x+i)-fx, ci=-1;
                if(gi<r) ci=gi; else if(gi>=fw-r) ci=fw-1-gi;
                if(ci>=0){ int c=CircleCov16(ci-r,cj-r,r); a=(alpha*c)>>4; }
            }
            d[i]=Mix256(s[i],d[i],(uint32_t)a);
        }
    }
}

/* ────────────────────────────────────────
   Bulanıklaştırma (cam / frosted glass) — kutu bulanıklığı, 2 tur
   ──────────────────────────────────────── */
static void BoxBlurLine(uint32_t* line,int n,int r){
    static uint32_t tmp[SW+SH];
    if(n<=1||r<=0) return;
    for(int i=0;i<n;i++) tmp[i]=line[i];
    int sr=0,sg=0,sb=0, cnt=2*r+1, inv=65536/cnt;
    for(int k=-r;k<=r;k++){ uint32_t c=tmp[k<0?0:(k>=n?n-1:k)]; sr+=(c>>16)&255; sg+=(c>>8)&255; sb+=c&255; }
    for(int i=0;i<n;i++){
        line[i]=((uint32_t)((sr*inv)>>16)<<16)|((uint32_t)((sg*inv)>>16)<<8)|(uint32_t)((sb*inv)>>16);
        int a=i+r+1; if(a>=n) a=n-1; int b=i-r; if(b<0) b=0;
        uint32_t ca=tmp[a], cb=tmp[b];
        sr+=((ca>>16)&255)-((cb>>16)&255); sg+=((ca>>8)&255)-((cb>>8)&255); sb+=(ca&255)-(cb&255);
    }
}
static void BlurRegion(int x,int y,int w,int h,int r,int iters){
    if(!FadeClamp(x,y,w,h)) return;
    static uint32_t col[SH];
    for(int it=0;it<iters;it++){
        for(int j=0;j<h;j++) BoxBlurLine(&backbuffer[(y+j)*SW+x],w,r);
        for(int i=0;i<w;i++){
            for(int j=0;j<h;j++) col[j]=backbuffer[(y+j)*SW+x+i];
            BoxBlurLine(col,h,r);
            for(int j=0;j<h;j++) backbuffer[(y+j)*SW+x+i]=col[j];
        }
    }
}

/* ────────────────────────────────────────
   Buzlu cam başlık çubuğu
   ──────────────────────────────────────── */
/* 1) Pencere çizilmeden ÖNCE: şeridin altındaki sahneyi bulanıklaştırıp ayır. */
static void GlassStripCapture(int x,int y,int w,int h){
    if(w<=0||h<=0||w>(int)SW||h>30||x<0||y<0||x+w>(int)SW||y+h>(int)SH) return;
    uint32_t* orig=g_glass_buf; uint32_t* blur=g_glass_buf+SW*32;
    for(int j=0;j<h;j++) for(int i=0;i<w;i++) orig[j*w+i]=backbuffer[(y+j)*SW+x+i];
    BlurRegion(x,y,w,h,5,2);
    for(int j=0;j<h;j++) for(int i=0;i<w;i++){ blur[j*w+i]=backbuffer[(y+j)*SW+x+i]; backbuffer[(y+j)*SW+x+i]=orig[j*w+i]; }
}
/* 2) Başlık zemini çizildikten SONRA: bulanık arka plan + yarı saydam renk (üst köşeler yuvarlak). */
static void GlassStripApply(int x,int y,int w,int h,int rtop,uint32_t ctop,uint32_t cbot,int alpha){
    if(w<=0||h<=0||w>(int)SW||h>30||x<0||y<0||x+w>(int)SW||y+h>(int)SH) return;
    const uint32_t* blur=g_glass_buf+SW*32;
    for(int j=0;j<h;j++){
        uint32_t gc=LerpColor(ctop,cbot,j,h>1?h-1:1);
        for(int i=0;i<w;i++){
            int cov=256;
            if(rtop>0&&j<rtop){ int ci=i<rtop?i:(i>=w-rtop?w-1-i:-1);
                if(ci>=0) cov=CircleCov16(ci-rtop,j-rtop,rtop)*16; }
            if(!cov) continue;
            uint32_t t=Mix256(blur[j*w+i],gc,(uint32_t)alpha);
            uint32_t* d=&backbuffer[(y+j)*SW+x+i];
            *d=Mix256(*d,t,(uint32_t)cov);
        }
    }
}

/* ────────────────────────────────────────
   İkon ölçekleme: 4x4 alt-örneklemeli, alfa-ağırlıklı (premultiplied) ortalama.
   Eski kod en-yakın-komşu kullanıyordu (64px ikonu 40px'e küçültünce kırık/
   tırtıklı görünüm). dst = dw*dh adet 0xAARRGGBB.
   ──────────────────────────────────────── */
static void ScaleImageAA(const uint32_t* src,int sw,int sh,uint32_t* dst,int dw,int dh){
    for(int py=0;py<dh;py++) for(int px=0;px<dw;px++){
        uint32_t sa=0,sr=0,sg=0,sb=0;
        for(int j=0;j<4;j++){
            int yy=(((py*4+j)*2+1)*sh)/(dh*8); if(yy>=sh) yy=sh-1;
            for(int i=0;i<4;i++){
                int xx=(((px*4+i)*2+1)*sw)/(dw*8); if(xx>=sw) xx=sw-1;
                uint32_t c=src[yy*sw+xx]; uint32_t a=c>>24;
                sa+=a; sr+=((c>>16)&255)*a; sg+=((c>>8)&255)*a; sb+=(c&255)*a;
            }
        }
        if(sa==0){ dst[py*dw+px]=0; continue; }
        dst[py*dw+px]=((sa>>4)<<24)|((sr/sa)<<16)|((sg/sa)<<8)|(sb/sa);
    }
}
static void BlitARGB(const uint32_t* img,int w,int h,int dx,int dy){
    for(int j=0;j<h;j++) for(int i=0;i<w;i++){
        uint32_t c=img[j*w+i]; uint32_t a=c>>24;
        if(a) BlendRGB(dx+i,dy+j,c,(int)a);
    }
}

/* Güç / yeniden başlat gibi sembol çizmek için: halka (dış/iç yarıçap, 1/8 px
 * hassasiyetle) — gap=1: üstte boşluk (power), gap=2: sağ-üstte boşluk (restart). */
static void DrawRingAA(int cx,int cy,int rOut8,int rIn8,uint32_t color,int alpha,int gap){
    int R=(rOut8+7)/8+1;
    for(int dy=-R;dy<=R;dy++) for(int dx=-R;dx<=R;dx++){
        int n=0;
        for(int sy=0;sy<4;sy++){ int Y=dy*8+2*sy+1;
            for(int sx=0;sx<4;sx++){ int X=dx*8+2*sx+1; int d2=X*X+Y*Y;
                if(d2>rOut8*rOut8||d2<rIn8*rIn8) continue;
                if(gap==1 && Y<0 && X>-20 && X<20) continue;
                if(gap==2 && X>0 && Y<0 && (-Y)<=X+8) continue;
                n++; } }
        if(n) BlendRGB(cx+dx,cy+dy,color,(n*alpha)>>4);
    }
}

/* Noktalı doku (masaüstü için) */
static void DrawDotPattern(int x, int y, int w, int h, uint32_t dot, int step) {
    for (int j = 0; j < h; j += step)
        for (int i = 0; i < w; i += step)
            PutPixel(x+i, y+j, dot);
}

/* ────────────────────────────────────────
   UTF-8 çözümleyici
   ──────────────────────────────────────── */
static unsigned int utf8_next(const char** s) {
    unsigned char c = (unsigned char)**s;
    if (!c) return 0;
    (*s)++;
    if (c < 0x80) return c;
    unsigned int cp;
    unsigned char c2 = (unsigned char)**s; (*s)++;
    if ((c & 0xE0) == 0xC0) {
        cp = ((unsigned int)(c & 0x1F) << 6) | (c2 & 0x3F);
        return cp;
    }
    /* 3-byte */
    unsigned char c3 = (unsigned char)**s; (*s)++;
    cp = ((unsigned int)(c & 0x0F) << 12) |
         ((unsigned int)(c2 & 0x3F) << 6) |
         (c3 & 0x3F);
    return cp;
}

/* ────────────────────────────────────────
   Karakter çizimi (UTF-8 codepoint)
   ──────────────────────────────────────── */
/* ───────────────────────────────────────────────────────────────────────────
 * Anti-aliased text. The glyphs are JetBrains Mono, pre-rasterised at build time by
 * tools/gen_font.py into font_aa.h (4-bit coverage), on the same 9-pixel character grid the
 * old 8x8 font used, so no layout had to change. The glyph cell is taller than the old 8 rows
 * (room for accents and descenders): it is placed so the text baseline sits at y+9, which keeps
 * text visually centred on the rows the layouts were written for (they centre 8-pixel text at y+4).
 * ─────────────────────────────────────────────────────────────────────────── */
static inline void AAPixel(int px, int py, uint32_t color, int a) {
    uint32_t* p = &backbuffer[py * SW + px];
    if (a >= 15) { *p = color; return; }
    uint32_t al = (uint32_t)a * 17u, d = *p;
    uint32_t r = (((d >> 16) & 255u) * (255u - al) + ((color >> 16) & 255u) * al + 127u) / 255u;
    uint32_t gr = (((d >> 8) & 255u) * (255u - al) + ((color >> 8) & 255u) * al + 127u) / 255u;
    uint32_t b = ((d & 255u) * (255u - al) + (color & 255u) * al + 127u) / 255u;
    *p = (r << 16) | (gr << 8) | b;
}
static void DrawGlyphAA(const unsigned char* g, int cw, int ch, int x, int y, uint32_t color) {
    int row0 = y < 0 ? -y : 0, row1 = (y + ch > (int)SH) ? (int)SH - y : ch;
    int col0 = x < 0 ? -x : 0, col1 = (x + cw > (int)SW) ? (int)SW - x : cw;
    for (int row = row0; row < row1; row++) {
        int base = row * cw;
        for (int col = col0; col < col1; col++) {
            int i = base + col;
            unsigned char byte = g[i >> 1];
            int a = (i & 1) ? (byte & 15) : (byte >> 4);
            if (a) AAPixel(x + col, y + row, color, a);
        }
    }
}
static void DrawCharCP(int x, int y, unsigned int cp, uint32_t color) {
    if (cp == ' ') return;
    DrawGlyphAA(font_aa1 + font_aa_index(cp) * FONT_AA1_BYTES, FONT_AA1_W, FONT_AA1_H, x, y - 5, color);
}
/* Large text: scale 1..3 (14 / 28 / 42 px fonts, real glyphs rather than blown-up pixels).
 * (x,y) is the top-left of the old 8x8 cell scaled by `scale`; the pitch is 9*scale.
 * Scale 2 and 3 contain ASCII and Turkish letters; anything else shows the placeholder box. */
static void DrawStringScaled(int x, int y, const char* s, int scale, uint32_t color) {
    if (!s) return;
    if (scale < 1) scale = 1;
    if (scale > 3) scale = 3;
    const unsigned char* tab = (scale == 1) ? font_aa1 : (scale == 2) ? font_aa2 : font_aa3;
    int cw = 9 * scale, ch = 18 * scale, bytes = (cw * ch + 1) / 2, by = y - 5 * scale;
    while (*s) {
        unsigned int cp = utf8_next(&s);
        if (!cp) break;
        if (cp != ' ') {
            int gi = (scale == 1) ? font_aa_index(cp) : font_aa_big_index(cp);
            DrawGlyphAA(tab + gi * bytes, cw, ch, x, by, color);
        }
        x += cw;
    }
}
static void DrawChar(int x, int y, char c, uint32_t color) {
    DrawCharCP(x, y, (unsigned char)c, color);
}

/* ─── DrawString: UTF-8 parse eder ─── */
static void DrawString(int x, int y, const char* str, uint32_t color) {
    if (!str) return;
    int ox = x;
    while (*str) {
        unsigned int cp = utf8_next(&str);
        if (cp == 0) break;
        if (cp == '\n') { y += 13; x = ox; }
        else if (cp == '\t') { x += 28; }
        else { DrawCharCP(x, y, cp, color); x += 9; }
    }
}

/* Gölgeli yazı (okunabilirlik için) */
static void DrawStringShadow(int x, int y, const char* str, uint32_t color) {
    DrawString(x+1, y+1, str, 0x202020);
    DrawString(x,   y,   str, color);
}

/* Verilen arkaplan rengine göre okunabilir metin rengi (siyah/beyaz) döner.
 * Basit göreli parlaklık (luminance) hesabı: açık zeminde siyah,
 * koyu zeminde beyaz metin daha okunaklı olur. */
static inline uint32_t ContrastTextColor(uint32_t bg){
    int r=(bg>>16)&0xFF, g=(bg>>8)&0xFF, b=bg&0xFF;
    int luma=(r*299+g*587+b*114)/1000; /* 0-255, ITU-R BT.601 ağırlıkları */
    return luma>140 ? 0x000000 : 0xFFFFFF;
}

/* Metni okunabilir kılmak için, arkaplanın parlaklığına göre siyah/beyaz
 * seçilmiş renkte ve karşıt renkte ince bir gölgeyle çizer — sabit bir
 * kutu/panel çizmeden (siyah dikdörtgen arkaplan yerine) her zemin
 * üzerinde okunaklı kalır. bgSample: metnin üzerine bineceği zeminden
 * alınmış temsili bir renk (ör. o bölgeyi domine eden renk). */
static void DrawStringAdaptive(int x, int y, const char* str, uint32_t bgSample) {
    uint32_t tc = ContrastTextColor(bgSample);
    uint32_t shadow = (tc==0x000000) ? 0xFFFFFF : 0x000000;
    DrawString(x+1, y+1, str, shadow);
    DrawString(x,   y,   str, tc);
}

/* Ortalı yazı */
static int StringWidth(const char* str) {
    if (!str) return 0;
    int w = 0;
    const char* p = str;
    while (*p) { utf8_next(&p); w += 9; }
    return w > 0 ? w - 1 : 0;
}

static void DrawStringCentered(int cx, int y, const char* str, uint32_t color) {
    int w = StringWidth(str);
    DrawString(cx - w/2, y, str, color);
}

/* ────────────────────────────────────────
   Alias (eski kodla uyum)
   ──────────────────────────────────────── */
#define DrawGradient DrawGradientV

#endif
