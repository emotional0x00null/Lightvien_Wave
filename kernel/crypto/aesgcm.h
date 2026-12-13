/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_AESGCM_H
#define CR_AESGCM_H
#include "sha2.h"
/* AES-128 (encrypt only) + GCM. */
static uint8_t g_aes_sbox[256]; static bool g_aes_sbox_ready=false;
static uint8_t aes_xt(uint8_t x){ return (uint8_t)((x<<1)^((x>>7)*0x1b)); }
static void aes_init_sbox(){
    if(g_aes_sbox_ready) return;
    uint8_t p=1,q=1;
    do{ p=p^(uint8_t)(p<<1)^((p&0x80)?0x1b:0); q^=q<<1; q^=q<<2; q^=q<<4; if(q&0x80) q^=0x09;
        uint8_t x=q^(uint8_t)((q<<1)|(q>>7))^(uint8_t)((q<<2)|(q>>6))^(uint8_t)((q<<3)|(q>>5))^(uint8_t)((q<<4)|(q>>4));
        g_aes_sbox[p]=x^0x63; }while(p!=1);
    g_aes_sbox[0]=0x63; g_aes_sbox_ready=true;
}
struct Aes128 { uint8_t rk[176]; };
static void aes128_key(Aes128* a,const uint8_t key[16]){
    aes_init_sbox(); cr_cpy(a->rk,key,16); uint8_t rc=1;
    for(int i=16;i<176;i+=4){
        uint8_t t[4]; cr_cpy(t,a->rk+i-4,4);
        if(i%16==0){ uint8_t k=t[0]; t[0]=g_aes_sbox[t[1]]^rc; t[1]=g_aes_sbox[t[2]]; t[2]=g_aes_sbox[t[3]]; t[3]=g_aes_sbox[k]; rc=aes_xt(rc); }
        for(int j=0;j<4;j++) a->rk[i+j]=a->rk[i-16+j]^t[j];
    }
}
static void aes128_enc(const Aes128* a,const uint8_t in[16],uint8_t out[16]){
    uint8_t s[16]; for(int i=0;i<16;i++) s[i]=in[i]^a->rk[i];
    for(int r=1;r<=10;r++){
        uint8_t t[16];
        for(int i=0;i<16;i++) t[i]=g_aes_sbox[s[i]];
        /* shift rows (column-major state) */
        uint8_t u[16];
        for(int c=0;c<4;c++) for(int row=0;row<4;row++) u[4*c+row]=t[4*((c+row)&3)+row];
        if(r<10){
            for(int c=0;c<4;c++){ uint8_t*x=u+4*c; uint8_t a0=x[0],a1=x[1],a2=x[2],a3=x[3];
                uint8_t e=a0^a1^a2^a3;
                x[0]=a0^e^aes_xt(a0^a1); x[1]=a1^e^aes_xt(a1^a2); x[2]=a2^e^aes_xt(a2^a3); x[3]=a3^e^aes_xt(a3^a0); }
        }
        for(int i=0;i<16;i++) s[i]=u[i]^a->rk[16*r+i];
    }
    cr_cpy(out,s,16);
}
/* GHASH multiply: x = x*h in GF(2^128) */
static void gcm_mul(uint8_t x[16],const uint8_t h[16]){
    uint8_t z[16]; cr_set(z,0,16); uint8_t v[16]; cr_cpy(v,h,16);
    for(int i=0;i<128;i++){
        if((x[i>>3]>>(7-(i&7)))&1) for(int k=0;k<16;k++) z[k]^=v[k];
        uint8_t lsb=v[15]&1;
        for(int k=15;k>0;k--) v[k]=(uint8_t)((v[k]>>1)|(v[k-1]<<7));
        v[0]>>=1; if(lsb) v[0]^=0xe1;
    }
    cr_cpy(x,z,16);
}
struct Gcm { Aes128 aes; uint8_t h[16]; };
static void gcm_init(Gcm* g,const uint8_t key[16]){ aes128_key(&g->aes,key); uint8_t z[16]; cr_set(z,0,16); aes128_enc(&g->aes,z,g->h); }
static void gcm_ghash_upd(const Gcm* g,uint8_t y[16],const uint8_t* d,int n){
    for(int i=0;i<n;i+=16){ int m=n-i; if(m>16) m=16; for(int k=0;k<m;k++) y[k]^=d[i+k]; gcm_mul(y,g->h); }
}
static void gcm_ctr(const Gcm* g,const uint8_t iv[12],uint32_t ctr0,const uint8_t* in,uint8_t* out,int n){
    uint8_t cb[16],ks[16]; cr_cpy(cb,iv,12); uint32_t c=ctr0;
    for(int i=0;i<n;i+=16){
        cb[12]=(uint8_t)(c>>24);cb[13]=(uint8_t)(c>>16);cb[14]=(uint8_t)(c>>8);cb[15]=(uint8_t)c; c++;
        aes128_enc(&g->aes,cb,ks); int m=n-i; if(m>16) m=16; for(int k=0;k<m;k++) out[i+k]=in[i+k]^ks[k];
    }
}
static void gcm_tag(const Gcm* g,const uint8_t iv[12],const uint8_t* aad,int al,const uint8_t* ct,int cl,uint8_t tag[16]){
    uint8_t y[16]; cr_set(y,0,16);
    gcm_ghash_upd(g,y,aad,al); gcm_ghash_upd(g,y,ct,cl);
    uint8_t lb[16]; uint64_t ab=(uint64_t)al*8, cb=(uint64_t)cl*8;
    for(int i=0;i<8;i++){ lb[i]=(uint8_t)(ab>>(56-8*i)); lb[8+i]=(uint8_t)(cb>>(56-8*i)); }
    gcm_ghash_upd(g,y,lb,16);
    uint8_t j0[16],ek[16]; cr_cpy(j0,iv,12); j0[12]=0;j0[13]=0;j0[14]=0;j0[15]=1; aes128_enc(&g->aes,j0,ek);
    for(int i=0;i<16;i++) tag[i]=y[i]^ek[i];
}
static void gcm_seal(const Gcm* g,const uint8_t iv[12],const uint8_t* aad,int al,const uint8_t* pt,int n,uint8_t* ct,uint8_t tag[16]){
    gcm_ctr(g,iv,2,pt,ct,n); gcm_tag(g,iv,aad,al,ct,n,tag);
}
static bool gcm_open(const Gcm* g,const uint8_t iv[12],const uint8_t* aad,int al,const uint8_t* ct,int n,const uint8_t tag[16],uint8_t* pt){
    uint8_t t[16]; gcm_tag(g,iv,aad,al,ct,n,t); if(!cr_eq(t,tag,16)) return false;
    gcm_ctr(g,iv,2,ct,pt,n); return true;
}
#endif
