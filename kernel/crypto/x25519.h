/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_X25519_H
#define CR_X25519_H
#include "sha2.h"
/* X25519 (TweetNaCl-derived field arithmetic). */
typedef int64_t gf25[16];
static void x_car(gf25 o){ for(int i=0;i<16;i++){ o[i]+=(1LL<<16); int64_t c=o[i]>>16; o[(i+1)*(i<15)]+=c-1+37*(c-1)*(i==15); o[i]-=c<<16; } }
static void x_sel(gf25 p,gf25 q,int b){ int64_t c=~(int64_t)(b-1); for(int i=0;i<16;i++){ int64_t t=c&(p[i]^q[i]); p[i]^=t; q[i]^=t; } }
static void x_pack(uint8_t* o,const gf25 n){
    gf25 m,t; for(int i=0;i<16;i++) t[i]=n[i]; x_car(t);x_car(t);x_car(t);
    for(int j=0;j<2;j++){ m[0]=t[0]-0xffed; for(int i=1;i<15;i++){ m[i]=t[i]-0xffff-((m[i-1]>>16)&1); m[i-1]&=0xffff; }
        m[15]=t[15]-0x7fff-((m[14]>>16)&1); int b=(int)((m[15]>>16)&1); m[14]&=0xffff; x_sel(t,m,1-b); }
    for(int i=0;i<16;i++){ o[2*i]=(uint8_t)(t[i]&0xff); o[2*i+1]=(uint8_t)(t[i]>>8); }
}
static void x_unpack(gf25 o,const uint8_t* n){ for(int i=0;i<16;i++) o[i]=n[2*i]+((int64_t)n[2*i+1]<<8); o[15]&=0x7fff; }
static void x_A(gf25 o,const gf25 a,const gf25 b){ for(int i=0;i<16;i++) o[i]=a[i]+b[i]; }
static void x_Z(gf25 o,const gf25 a,const gf25 b){ for(int i=0;i<16;i++) o[i]=a[i]-b[i]; }
static void x_M(gf25 o,const gf25 a,const gf25 b){
    int64_t t[31]; for(int i=0;i<31;i++) t[i]=0;
    for(int i=0;i<16;i++) for(int j=0;j<16;j++) t[i+j]+=a[i]*b[j];
    for(int i=0;i<15;i++) t[i]+=38*t[i+16];
    for(int i=0;i<16;i++) o[i]=t[i]; x_car(o); x_car(o);
}
static void x_S(gf25 o,const gf25 a){ x_M(o,a,a); }
static void x_inv(gf25 o,const gf25 i){ gf25 c; for(int a=0;a<16;a++) c[a]=i[a];
    for(int a=253;a>=0;a--){ x_S(c,c); if(a!=2&&a!=4) x_M(c,c,i); } for(int a=0;a<16;a++) o[a]=c[a]; }
static void x25519(uint8_t q[32],const uint8_t n[32],const uint8_t p[32]){
    uint8_t z[32]; for(int i=0;i<32;i++) z[i]=n[i]; z[31]=(uint8_t)((n[31]&127)|64); z[0]&=248;
    gf25 x,a,b,c,d,e,f; static const gf25 k121665={0xDB41,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    x_unpack(x,p);
    for(int i=0;i<16;i++){ b[i]=x[i]; d[i]=a[i]=c[i]=0; } a[0]=d[0]=1;
    for(int i=254;i>=0;--i){ int r=(z[i>>3]>>(i&7))&1;
        x_sel(a,b,r); x_sel(c,d,r); x_A(e,a,c); x_Z(a,a,c); x_A(c,b,d); x_Z(b,b,d); x_S(d,e); x_S(f,a);
        x_M(a,c,a); x_M(c,b,e); x_A(e,a,c); x_Z(a,a,c); x_S(b,a); x_Z(c,d,f); x_M(a,c,k121665); x_A(a,a,d);
        x_M(c,c,a); x_M(a,d,f); x_M(d,b,x); x_S(b,e); x_sel(a,b,r); x_sel(c,d,r); }
    gf25 inv; x_inv(inv,c); x_M(a,a,inv); x_pack(q,a);
}
static void x25519_base(uint8_t q[32],const uint8_t n[32]){ uint8_t g[32]; cr_set(g,0,32); g[0]=9; x25519(q,n,g); }
#endif
