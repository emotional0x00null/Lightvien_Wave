/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_SHA2_H
#define CR_SHA2_H
#include <stdint.h>
/* SHA-256 / SHA-384 / SHA-512, HMAC, TLS 1.2 PRF. Freestanding. */

static inline void cr_cpy(void* d,const void* s,unsigned long n){ uint8_t* a=(uint8_t*)d; const uint8_t* b=(const uint8_t*)s; for(unsigned long i=0;i<n;i++) a[i]=b[i]; }
static inline void cr_set(void* d,int v,unsigned long n){ uint8_t* a=(uint8_t*)d; for(unsigned long i=0;i<n;i++) a[i]=(uint8_t)v; }
static inline bool cr_eq(const void* x,const void* y,unsigned long n){ const uint8_t* a=(const uint8_t*)x; const uint8_t* b=(const uint8_t*)y; uint8_t d=0; for(unsigned long i=0;i<n;i++) d|=a[i]^b[i]; return d==0; }

struct Sha256 { uint32_t h[8]; uint8_t buf[64]; uint64_t len; int bl; };
static const uint32_t SHA256_K[64]={
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static inline uint32_t cr_ror32(uint32_t x,int n){ return (x>>n)|(x<<(32-n)); }
static void sha256_block(Sha256* c,const uint8_t* p){
    uint32_t w[64],a,b,cc,d,e,f,g,h;
    for(int i=0;i<16;i++) w[i]=((uint32_t)p[4*i]<<24)|((uint32_t)p[4*i+1]<<16)|((uint32_t)p[4*i+2]<<8)|p[4*i+3];
    for(int i=16;i<64;i++){ uint32_t s0=cr_ror32(w[i-15],7)^cr_ror32(w[i-15],18)^(w[i-15]>>3), s1=cr_ror32(w[i-2],17)^cr_ror32(w[i-2],19)^(w[i-2]>>10); w[i]=w[i-16]+s0+w[i-7]+s1; }
    a=c->h[0];b=c->h[1];cc=c->h[2];d=c->h[3];e=c->h[4];f=c->h[5];g=c->h[6];h=c->h[7];
    for(int i=0;i<64;i++){
        uint32_t S1=cr_ror32(e,6)^cr_ror32(e,11)^cr_ror32(e,25), ch=(e&f)^(~e&g), t1=h+S1+ch+SHA256_K[i]+w[i];
        uint32_t S0=cr_ror32(a,2)^cr_ror32(a,13)^cr_ror32(a,22), mj=(a&b)^(a&cc)^(b&cc), t2=S0+mj;
        h=g;g=f;f=e;e=d+t1;d=cc;cc=b;b=a;a=t1+t2;
    }
    c->h[0]+=a;c->h[1]+=b;c->h[2]+=cc;c->h[3]+=d;c->h[4]+=e;c->h[5]+=f;c->h[6]+=g;c->h[7]+=h;
}
static void sha256_init(Sha256* c){
    static const uint32_t iv[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    for(int i=0;i<8;i++) c->h[i]=iv[i]; c->len=0; c->bl=0;
}
static void sha256_update(Sha256* c,const void* d,unsigned long n){
    const uint8_t* p=(const uint8_t*)d; c->len+=n;
    while(n){ int t=64-c->bl; if((unsigned long)t>n) t=(int)n; cr_cpy(c->buf+c->bl,p,t); c->bl+=t; p+=t; n-=t;
        if(c->bl==64){ sha256_block(c,c->buf); c->bl=0; } }
}
static void sha256_final(Sha256* c,uint8_t out[32]){
    uint64_t bits=c->len*8; uint8_t pad=0x80; sha256_update(c,&pad,1); pad=0;
    while(c->bl!=56) sha256_update(c,&pad,1);
    uint8_t lb[8]; for(int i=0;i<8;i++) lb[i]=(uint8_t)(bits>>(56-8*i)); 
    c->len-=0; /* length bytes do not count */ 
    sha256_update(c,lb,8);
    for(int i=0;i<8;i++){ out[4*i]=(uint8_t)(c->h[i]>>24); out[4*i+1]=(uint8_t)(c->h[i]>>16); out[4*i+2]=(uint8_t)(c->h[i]>>8); out[4*i+3]=(uint8_t)c->h[i]; }
}
static void sha256(const void* d,unsigned long n,uint8_t out[32]){ Sha256 c; sha256_init(&c); sha256_update(&c,d,n); sha256_final(&c,out); }

/* SHA-512 family */
struct Sha512 { uint64_t h[8]; uint8_t buf[128]; uint64_t len; int bl; int outlen; };
static const uint64_t SHA512_K[80]={
0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL};
static inline uint64_t cr_ror64(uint64_t x,int n){ return (x>>n)|(x<<(64-n)); }
static void sha512_block(Sha512* c,const uint8_t* p){
    uint64_t w[80],a,b,cc,d,e,f,g,h;
    for(int i=0;i<16;i++){ uint64_t v=0; for(int k=0;k<8;k++) v=(v<<8)|p[8*i+k]; w[i]=v; }
    for(int i=16;i<80;i++){ uint64_t s0=cr_ror64(w[i-15],1)^cr_ror64(w[i-15],8)^(w[i-15]>>7), s1=cr_ror64(w[i-2],19)^cr_ror64(w[i-2],61)^(w[i-2]>>6); w[i]=w[i-16]+s0+w[i-7]+s1; }
    a=c->h[0];b=c->h[1];cc=c->h[2];d=c->h[3];e=c->h[4];f=c->h[5];g=c->h[6];h=c->h[7];
    for(int i=0;i<80;i++){
        uint64_t S1=cr_ror64(e,14)^cr_ror64(e,18)^cr_ror64(e,41), ch=(e&f)^(~e&g), t1=h+S1+ch+SHA512_K[i]+w[i];
        uint64_t S0=cr_ror64(a,28)^cr_ror64(a,34)^cr_ror64(a,39), mj=(a&b)^(a&cc)^(b&cc), t2=S0+mj;
        h=g;g=f;f=e;e=d+t1;d=cc;cc=b;b=a;a=t1+t2;
    }
    c->h[0]+=a;c->h[1]+=b;c->h[2]+=cc;c->h[3]+=d;c->h[4]+=e;c->h[5]+=f;c->h[6]+=g;c->h[7]+=h;
}
static void sha512_init(Sha512* c,bool is384){
    static const uint64_t iv512[8]={0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL};
    static const uint64_t iv384[8]={0xcbbb9d5dc1059ed8ULL,0x629a292a367cd507ULL,0x9159015a3070dd17ULL,0x152fecd8f70e5939ULL,0x67332667ffc00b31ULL,0x8eb44a8768581511ULL,0xdb0c2e0d64f98fa7ULL,0x47b5481dbefa4fa4ULL};
    for(int i=0;i<8;i++) c->h[i]=is384?iv384[i]:iv512[i]; c->len=0; c->bl=0; c->outlen=is384?48:64;
}
static void sha512_update(Sha512* c,const void* d,unsigned long n){
    const uint8_t* p=(const uint8_t*)d; c->len+=n;
    while(n){ int t=128-c->bl; if((unsigned long)t>n) t=(int)n; cr_cpy(c->buf+c->bl,p,t); c->bl+=t; p+=t; n-=t;
        if(c->bl==128){ sha512_block(c,c->buf); c->bl=0; } }
}
static void sha512_final(Sha512* c,uint8_t* out){
    uint64_t bits=c->len*8; uint8_t pad=0x80; sha512_update(c,&pad,1); pad=0;
    while(c->bl!=112) sha512_update(c,&pad,1);
    uint8_t lb[16]; for(int i=0;i<8;i++) lb[i]=0; for(int i=0;i<8;i++) lb[8+i]=(uint8_t)(bits>>(56-8*i));
    sha512_update(c,lb,16);
    for(int i=0;i<c->outlen;i++) out[i]=(uint8_t)(c->h[i/8]>>(56-8*(i%8)));
}
static void sha384(const void* d,unsigned long n,uint8_t out[48]){ Sha512 c; sha512_init(&c,true); sha512_update(&c,d,n); sha512_final(&c,out); }
static void sha512(const void* d,unsigned long n,uint8_t out[64]){ Sha512 c; sha512_init(&c,false); sha512_update(&c,d,n); sha512_final(&c,out); }

/* HMAC-SHA256 */
static void hmac_sha256(const uint8_t* key,int kl,const uint8_t* d1,int n1,const uint8_t* d2,int n2,const uint8_t* d3,int n3,uint8_t out[32]){
    uint8_t k[64]; cr_set(k,0,64);
    if(kl>64){ sha256(key,kl,k); } else cr_cpy(k,key,kl);
    uint8_t ip[64],op[64]; for(int i=0;i<64;i++){ ip[i]=k[i]^0x36; op[i]=k[i]^0x5c; }
    Sha256 c; uint8_t in[32];
    sha256_init(&c); sha256_update(&c,ip,64); if(n1) sha256_update(&c,d1,n1); if(n2) sha256_update(&c,d2,n2); if(n3) sha256_update(&c,d3,n3); sha256_final(&c,in);
    sha256_init(&c); sha256_update(&c,op,64); sha256_update(&c,in,32); sha256_final(&c,out);
}
/* TLS 1.2 PRF (P_SHA256): out = PRF(secret,label,seed) */
static void tls_prf(const uint8_t* secret,int sl,const char* label,const uint8_t* seed,int seedl,uint8_t* out,int outl){
    uint8_t ls[128]; int ln=0; while(label[ln]){ ls[ln]=(uint8_t)label[ln]; ln++; }
    cr_cpy(ls+ln,seed,seedl); int lsl=ln+seedl;
    uint8_t A[32]; hmac_sha256(secret,sl,ls,lsl,0,0,0,0,A);
    int pos=0;
    while(pos<outl){
        uint8_t t[32]; hmac_sha256(secret,sl,A,32,ls,lsl,0,0,t);
        int n=outl-pos; if(n>32) n=32; cr_cpy(out+pos,t,n); pos+=n;
        uint8_t A2[32]; hmac_sha256(secret,sl,A,32,0,0,0,0,A2); cr_cpy(A,A2,32);
    }
}
#endif
