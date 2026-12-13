/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_RNG_H
#define CR_RNG_H
#include "sha2.h"
/* Hash-based DRBG seeded from RDRAND (if present), TSC jitter and caller-supplied entropy.
 * Hobby-grade entropy: on CPUs without RDRAND the seed comes from timing jitter. */
static uint8_t g_rng_key[32]; static uint64_t g_rng_ctr=0; static bool g_rng_ready=false; static Sha256 g_rng_pool; static bool g_rng_pool_init=false;
static inline uint64_t cr_rdtsc(){ uint32_t lo,hi; __asm__ volatile("rdtsc":"=a"(lo),"=d"(hi)); return ((uint64_t)hi<<32)|lo; }
static bool cr_has_rdrand(){ uint32_t a=1,b,c=0,d; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d)); return (c>>30)&1; }
static void cr_rng_mix(const void* d,int n){ if(!g_rng_pool_init){ sha256_init(&g_rng_pool); g_rng_pool_init=true; } sha256_update(&g_rng_pool,d,n); }
static void cr_rng_mix32(uint32_t v){ cr_rng_mix(&v,4); }
static void cr_rng_reseed(){
    cr_rng_mix(&g_rng_ctr,8); uint64_t t=cr_rdtsc(); cr_rng_mix(&t,8);
    if(cr_has_rdrand()){ for(int i=0;i<8;i++){ uint64_t v=0; unsigned char ok=0; for(int k=0;k<10&&!ok;k++) __asm__ volatile("rdrand %0; setc %1":"=r"(v),"=qm"(ok)); if(ok) cr_rng_mix(&v,8); } }
    /* timing jitter: many TSC deltas around memory-touching busy loops */
    volatile uint32_t sink=0; uint64_t prev=cr_rdtsc();
    for(int i=0;i<512;i++){ for(int k=0;k<(int)(37+(prev&63));k++) sink+=k*i; uint64_t now=cr_rdtsc(); uint64_t dl=now-prev; prev=now; cr_rng_mix(&dl,8); }
    uint8_t h[32]; Sha256 c=g_rng_pool; sha256_final(&c,h);
    hmac_sha256(g_rng_key,32,h,32,0,0,0,0,g_rng_key); g_rng_ready=true;
}
static void cr_random(uint8_t* out,int n){
    if(!g_rng_ready) cr_rng_reseed();
    else { uint64_t t=cr_rdtsc(); cr_rng_mix(&t,8); }
    int pos=0; while(pos<n){ uint8_t ctr[8]; for(int i=0;i<8;i++) ctr[i]=(uint8_t)(g_rng_ctr>>(8*i)); g_rng_ctr++;
        uint8_t blk[32]; hmac_sha256(g_rng_key,32,ctr,8,0,0,0,0,blk); int m=n-pos; if(m>32) m=32; cr_cpy(out+pos,blk,m); pos+=m; }
    uint8_t nk[32]; hmac_sha256(g_rng_key,32,(const uint8_t*)"ratchet",7,0,0,0,0,nk); cr_cpy(g_rng_key,nk,32);
}
#endif
