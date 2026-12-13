/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_BIGNUM_H
#define CR_BIGNUM_H
#include "sha2.h"
#include "curves.h"
/* Montgomery big-number arithmetic (little-endian 32-bit limbs), RSA verify,
 * ECDSA verify and ECDH on P-256/P-384. Not constant time (verification of
 * public data; ECDH uses a throw-away ephemeral key). */
#define BN_MAXL 130
#define EC_L 12

struct Mont { uint32_t n[BN_MAXL]; uint32_t rr[BN_MAXL]; uint32_t n0; int len; };

static void bn_from_be(uint32_t* r,int len,const uint8_t* b,int n){
    for(int i=0;i<len;i++) r[i]=0;
    for(int i=0;i<n;i++){ int pos=n-1-i; if(pos/4<len) r[pos/4]|=(uint32_t)b[i]<<(8*(pos%4)); }
}
static void bn_to_be(const uint32_t* a,int len,uint8_t* out,int n){
    for(int i=0;i<n;i++){ int pos=n-1-i; out[i]=(pos/4<len)?(uint8_t)(a[pos/4]>>(8*(pos%4))):0; }
}
static int bn_cmp(const uint32_t* a,const uint32_t* b,int len){
    for(int i=len-1;i>=0;i--){ if(a[i]>b[i]) return 1; if(a[i]<b[i]) return -1; } return 0;
}
static uint32_t bn_sub(uint32_t* r,const uint32_t* a,const uint32_t* b,int len){
    uint64_t br=0; for(int i=0;i<len;i++){ uint64_t t=(uint64_t)a[i]-b[i]-br; r[i]=(uint32_t)t; br=(t>>63)&1; } return (uint32_t)br;
}
static uint32_t bn_add(uint32_t* r,const uint32_t* a,const uint32_t* b,int len){
    uint64_t c=0; for(int i=0;i<len;i++){ uint64_t t=(uint64_t)a[i]+b[i]+c; r[i]=(uint32_t)t; c=t>>32; } return (uint32_t)c;
}
static bool bn_iszero(const uint32_t* a,int len){ for(int i=0;i<len;i++) if(a[i]) return false; return true; }

static bool mont_init(Mont* m,const uint8_t* nbe,int nbytes){
    int len=(nbytes+3)/4; if(len<1||len>BN_MAXL-2) return false;
    m->len=len; bn_from_be(m->n,len,nbe,nbytes);
    if(!(m->n[0]&1)) return false;
    uint32_t x=m->n[0]; for(int i=0;i<5;i++) x*=2-m->n[0]*x;
    m->n0=(uint32_t)(0u-x);
    uint32_t r[BN_MAXL]; for(int i=0;i<len;i++) r[i]=0; r[0]=1;
    for(int it=0;it<64*len;it++){
        uint32_t carry=0; for(int i=0;i<len;i++){ uint32_t t=r[i]; r[i]=(t<<1)|carry; carry=t>>31; }
        if(carry||bn_cmp(r,m->n,len)>=0) bn_sub(r,r,m->n,len);
    }
    for(int i=0;i<len;i++) m->rr[i]=r[i];
    return true;
}
static void mont_mul(const Mont* m,const uint32_t* a,const uint32_t* b,uint32_t* res){
    int len=m->len; uint32_t t[BN_MAXL+2]; for(int i=0;i<len+2;i++) t[i]=0;
    for(int i=0;i<len;i++){
        uint64_t c=0;
        for(int j=0;j<len;j++){ uint64_t s=(uint64_t)t[j]+(uint64_t)a[j]*b[i]+c; t[j]=(uint32_t)s; c=s>>32; }
        uint64_t s=(uint64_t)t[len]+c; t[len]=(uint32_t)s; t[len+1]=(uint32_t)(s>>32);
        uint32_t mm=t[0]*m->n0;
        s=(uint64_t)t[0]+(uint64_t)mm*m->n[0]; c=s>>32;
        for(int j=1;j<len;j++){ s=(uint64_t)t[j]+(uint64_t)mm*m->n[j]+c; t[j-1]=(uint32_t)s; c=s>>32; }
        s=(uint64_t)t[len]+c; t[len-1]=(uint32_t)s; c=s>>32;
        t[len]=t[len+1]+(uint32_t)c;
    }
    if(t[len]||bn_cmp(t,m->n,len)>=0) bn_sub(t,t,m->n,len);
    for(int i=0;i<len;i++) res[i]=t[i];
}
static void mont_to(const Mont* m,const uint32_t* a,uint32_t* r){ mont_mul(m,a,m->rr,r); }
static void mont_from(const Mont* m,const uint32_t* a,uint32_t* r){ uint32_t one[BN_MAXL]; for(int i=0;i<m->len;i++) one[i]=0; one[0]=1; mont_mul(m,a,one,r); }
/* r = base^exp (all in Montgomery form), exp is big-endian bytes */
static void mont_pow_be(const Mont* m,const uint32_t* base_m,const uint8_t* e,int en,uint32_t* r){
    int len=m->len; uint32_t one[BN_MAXL],acc[BN_MAXL]; for(int i=0;i<len;i++) one[i]=0; one[0]=1; mont_to(m,one,acc);
    for(int i=0;i<en;i++) for(int b=7;b>=0;b--){ mont_mul(m,acc,acc,acc); if((e[i]>>b)&1) mont_mul(m,acc,base_m,acc); }
    for(int i=0;i<len;i++) r[i]=acc[i];
}

/* ---- RSA PKCS#1 v1.5 verification ---- */
/* hash_id: 1=sha256,2=sha384,3=sha512 */
static bool rsa_pkcs1_verify(const uint8_t* n,int nl,const uint8_t* e,int el,int hash_id,const uint8_t* hash,int hl,const uint8_t* sig,int sl){
    while(nl>0&&n[0]==0){ n++; nl--; }
    if(nl<64||nl>512||sl!=nl) return false;
    static Mont m; if(!mont_init(&m,n,nl)) return false;
    uint32_t s[BN_MAXL],sm[BN_MAXL],r[BN_MAXL]; bn_from_be(s,m.len,sig,sl);
    if(bn_cmp(s,m.n,m.len)>=0) return false;
    mont_to(&m,s,sm); mont_pow_be(&m,sm,e,el,sm); mont_from(&m,sm,r);
    uint8_t em[512]; bn_to_be(r,m.len,em,nl);
    static const uint8_t P256[19]={0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20};
    static const uint8_t P384[19]={0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30};
    static const uint8_t P512[19]={0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03,0x05,0x00,0x04,0x40};
    const uint8_t* pre=hash_id==1?P256:hash_id==2?P384:P512;
    int tl=19+hl; if(nl<tl+11) return false;
    if(em[0]!=0||em[1]!=1) return false;
    int ps=nl-tl-3; for(int i=0;i<ps;i++) if(em[2+i]!=0xFF) return false;
    if(em[2+ps]!=0) return false;
    uint8_t* t=em+3+ps;
    return cr_eq(t,pre,19)&&cr_eq(t+19,hash,hl);
}

/* ---- Elliptic curves (a = -3) ---- */
struct EcCurve { Mont f,o; uint32_t b_m[EC_L],gx_m[EC_L],gy_m[EC_L],one_m[EC_L]; int nb,len; int id; };
struct EcPt { uint32_t x[EC_L],y[EC_L],z[EC_L]; bool inf; };

static bool ec_init(EcCurve* c,int id){ /* 256 or 384 */
    const uint8_t *P,*B,*N,*GX,*GY; int nb;
    if(id==256){ P=CV_P256_P;B=CV_P256_B;N=CV_P256_N;GX=CV_P256_GX;GY=CV_P256_GY;nb=32; }
    else if(id==384){ P=CV_P384_P;B=CV_P384_B;N=CV_P384_N;GX=CV_P384_GX;GY=CV_P384_GY;nb=48; }
    else return false;
    c->id=id; c->nb=nb; c->len=nb/4;
    if(!mont_init(&c->f,P,nb)||!mont_init(&c->o,N,nb)) return false;
    uint32_t t[EC_L];
    bn_from_be(t,c->len,B,nb); mont_to(&c->f,t,c->b_m);
    bn_from_be(t,c->len,GX,nb); mont_to(&c->f,t,c->gx_m);
    bn_from_be(t,c->len,GY,nb); mont_to(&c->f,t,c->gy_m);
    for(int i=0;i<c->len;i++) t[i]=0; t[0]=1; mont_to(&c->f,t,c->one_m);
    return true;
}
static void fe_add(const EcCurve* c,uint32_t* r,const uint32_t* a,const uint32_t* b){
    int l=c->len; uint32_t carry=bn_add(r,a,b,l); if(carry||bn_cmp(r,c->f.n,l)>=0) bn_sub(r,r,c->f.n,l);
}
static void fe_sub(const EcCurve* c,uint32_t* r,const uint32_t* a,const uint32_t* b){
    int l=c->len; uint32_t br=bn_sub(r,a,b,l); if(br) bn_add(r,r,c->f.n,l);
}
static void fe_mul(const EcCurve* c,uint32_t* r,const uint32_t* a,const uint32_t* b){ mont_mul(&c->f,a,b,r); }
static bool fe_eq(const EcCurve* c,const uint32_t* a,const uint32_t* b){ return bn_cmp(a,b,c->len)==0; }

static void ec_dbl(const EcCurve* c,EcPt* r,const EcPt* p){
    if(p->inf||bn_iszero(p->y,c->len)){ r->inf=true; return; }
    int l=c->len; uint32_t delta[EC_L],gamma[EC_L],beta[EC_L],alpha[EC_L],t1[EC_L],t2[EC_L],x3[EC_L],y3[EC_L],z3[EC_L];
    fe_mul(c,delta,p->z,p->z); fe_mul(c,gamma,p->y,p->y); fe_mul(c,beta,p->x,gamma);
    fe_sub(c,t1,p->x,delta); fe_add(c,t2,p->x,delta); fe_mul(c,alpha,t1,t2);
    fe_add(c,t1,alpha,alpha); fe_add(c,alpha,t1,alpha);              /* 3*(x-d)(x+d) */
    fe_mul(c,x3,alpha,alpha);
    fe_add(c,t1,beta,beta); fe_add(c,t1,t1,t1); fe_add(c,t2,t1,t1);   /* t1=4beta, t2=8beta */
    fe_sub(c,x3,x3,t2);
    fe_add(c,z3,p->y,p->z); fe_mul(c,z3,z3,z3); fe_sub(c,z3,z3,gamma); fe_sub(c,z3,z3,delta);
    fe_sub(c,t1,t1,x3); fe_mul(c,y3,alpha,t1);
    fe_mul(c,t2,gamma,gamma); fe_add(c,t2,t2,t2); fe_add(c,t2,t2,t2); fe_add(c,t2,t2,t2); /* 8gamma^2 */
    fe_sub(c,y3,y3,t2);
    for(int i=0;i<l;i++){ r->x[i]=x3[i]; r->y[i]=y3[i]; r->z[i]=z3[i]; } r->inf=false;
}
static void ec_add(const EcCurve* c,EcPt* r,const EcPt* p,const EcPt* q){
    if(p->inf){ *r=*q; return; } if(q->inf){ *r=*p; return; }
    int l=c->len; uint32_t z1z1[EC_L],z2z2[EC_L],u1[EC_L],u2[EC_L],s1[EC_L],s2[EC_L],h[EC_L],i_[EC_L],j[EC_L],rr[EC_L],v[EC_L],t[EC_L],x3[EC_L],y3[EC_L],z3[EC_L];
    fe_mul(c,z1z1,p->z,p->z); fe_mul(c,z2z2,q->z,q->z);
    fe_mul(c,u1,p->x,z2z2); fe_mul(c,u2,q->x,z1z1);
    fe_mul(c,t,q->z,z2z2); fe_mul(c,s1,p->y,t);
    fe_mul(c,t,p->z,z1z1); fe_mul(c,s2,q->y,t);
    fe_sub(c,h,u2,u1); fe_sub(c,rr,s2,s1);
    if(bn_iszero(h,l)){ if(bn_iszero(rr,l)){ ec_dbl(c,r,p); } else r->inf=true; return; }
    fe_add(c,rr,rr,rr);
    fe_add(c,t,h,h); fe_mul(c,i_,t,t); fe_mul(c,j,h,i_); fe_mul(c,v,u1,i_);
    fe_mul(c,x3,rr,rr); fe_sub(c,x3,x3,j); fe_sub(c,x3,x3,v); fe_sub(c,x3,x3,v);
    fe_sub(c,t,v,x3); fe_mul(c,y3,rr,t); fe_mul(c,t,s1,j); fe_add(c,t,t,t); fe_sub(c,y3,y3,t);
    fe_add(c,z3,p->z,q->z); fe_mul(c,z3,z3,z3); fe_sub(c,z3,z3,z1z1); fe_sub(c,z3,z3,z2z2); fe_mul(c,z3,z3,h);
    for(int i=0;i<l;i++){ r->x[i]=x3[i]; r->y[i]=y3[i]; r->z[i]=z3[i]; } r->inf=false;
}
static void ec_mul(const EcCurve* c,EcPt* r,const EcPt* p,const uint8_t* k,int kn){
    EcPt acc; acc.inf=true;
    for(int i=0;i<kn;i++) for(int b=7;b>=0;b--){ ec_dbl(c,&acc,&acc); if((k[i]>>b)&1) ec_add(c,&acc,&acc,p); }
    *r=acc;
}
static bool ec_affine(const EcCurve* c,const EcPt* p,uint32_t* x,uint32_t* y){ /* standard-form outputs */
    if(p->inf) return false;
    int l=c->len; uint8_t e[48]; /* p-2 */
    cr_cpy(e,c->id==256?CV_P256_P:CV_P384_P,c->nb); e[c->nb-1]-=2; /* low byte of p is 0xff */
    uint32_t zi[EC_L],zi2[EC_L],zi3[EC_L],t[EC_L];
    mont_pow_be(&c->f,p->z,e,c->nb,zi); fe_mul(c,zi2,zi,zi); fe_mul(c,zi3,zi2,zi);
    fe_mul(c,t,p->x,zi2); mont_from(&c->f,t,x);
    fe_mul(c,t,p->y,zi3); mont_from(&c->f,t,y); (void)l; return true;
}
static bool ec_on_curve(const EcCurve* c,const uint32_t* xm,const uint32_t* ym){
    uint32_t l1[EC_L],r1[EC_L],t[EC_L]; fe_mul(c,l1,ym,ym);
    fe_mul(c,t,xm,xm); fe_mul(c,r1,t,xm);
    uint32_t x3[EC_L]; fe_add(c,x3,xm,xm); fe_add(c,x3,x3,xm);
    fe_sub(c,r1,r1,x3); fe_add(c,r1,r1,c->b_m);
    return fe_eq(c,l1,r1);
}
static bool ec_load_pub(const EcCurve* c,EcPt* q,const uint8_t* x,const uint8_t* y){
    uint32_t t[EC_L]; bn_from_be(t,c->len,x,c->nb); if(bn_cmp(t,c->f.n,c->len)>=0) return false; mont_to(&c->f,t,q->x);
    bn_from_be(t,c->len,y,c->nb); if(bn_cmp(t,c->f.n,c->len)>=0) return false; mont_to(&c->f,t,q->y);
    for(int i=0;i<c->len;i++) q->z[i]=c->one_m[i]; q->inf=false;
    return ec_on_curve(c,q->x,q->y);
}
static void ec_base(const EcCurve* c,EcPt* g){ for(int i=0;i<c->len;i++){ g->x[i]=c->gx_m[i]; g->y[i]=c->gy_m[i]; g->z[i]=c->one_m[i]; } g->inf=false; }

/* pub is 0x04||X||Y; r,s big-endian of nb bytes each (caller pads) */
static bool ecdsa_verify(int curve,const uint8_t* pub,int publ,const uint8_t* hash,int hl,const uint8_t* r,int rl,const uint8_t* s,int sl){
    static EcCurve c; if(!ec_init(&c,curve)) return false;
    int nb=c.nb,l=c.len; if(publ!=1+2*nb||pub[0]!=4) return false;
    while(rl>nb&&r[0]==0){ r++; rl--; } while(sl>nb&&s[0]==0){ s++; sl--; } if(rl>nb||sl>nb||rl<1||sl<1) return false;
    EcPt q; if(!ec_load_pub(&c,&q,pub+1,pub+1+nb)) return false;
    uint32_t rv[EC_L],sv[EC_L],ev[EC_L],t[EC_L];
    bn_from_be(rv,l,r,rl); bn_from_be(sv,l,s,sl);
    if(bn_iszero(rv,l)||bn_iszero(sv,l)||bn_cmp(rv,c.o.n,l)>=0||bn_cmp(sv,c.o.n,l)>=0) return false;
    int hn=hl>nb?nb:hl; bn_from_be(ev,l,hash,hn);
    if(bn_cmp(ev,c.o.n,l)>=0) bn_sub(ev,ev,c.o.n,l);
    uint32_t sm[EC_L],w[EC_L],em[EC_L],rm[EC_L],u1m[EC_L],u2m[EC_L],u1[EC_L],u2[EC_L];
    uint8_t ex[48]; cr_cpy(ex,c.id==256?CV_P256_N:CV_P384_N,nb); ex[nb-1]-=2; /* n-2 (n ends ...51 / ...73) */
    mont_to(&c.o,sv,sm); mont_pow_be(&c.o,sm,ex,nb,w);
    mont_to(&c.o,ev,em); mont_to(&c.o,rv,rm);
    mont_mul(&c.o,em,w,u1m); mont_mul(&c.o,rm,w,u2m);
    mont_from(&c.o,u1m,u1); mont_from(&c.o,u2m,u2);
    uint8_t k1[48],k2[48]; bn_to_be(u1,l,k1,nb); bn_to_be(u2,l,k2,nb);
    EcPt g,a,b,sum; ec_base(&c,&g); ec_mul(&c,&a,&g,k1,nb); ec_mul(&c,&b,&q,k2,nb); ec_add(&c,&sum,&a,&b);
    uint32_t ax[EC_L],ay[EC_L]; if(!ec_affine(&c,&sum,ax,ay)) return false;
    if(bn_cmp(ax,c.o.n,l)>=0) bn_sub(ax,ax,c.o.n,l);
    (void)t; return bn_cmp(ax,rv,l)==0;
}
/* ECDH: out_pub = 04||X||Y of d*G, shared = X of d*Q. d is nb random bytes. */
static bool ecdh_pub(int curve,const uint8_t* d,uint8_t* pub){
    static EcCurve c; if(!ec_init(&c,curve)) return false;
    EcPt g,r; ec_base(&c,&g); ec_mul(&c,&r,&g,d,c.nb);
    uint32_t x[EC_L],y[EC_L]; if(!ec_affine(&c,&r,x,y)) return false;
    pub[0]=4; bn_to_be(x,c.len,pub+1,c.nb); bn_to_be(y,c.len,pub+1+c.nb,c.nb); return true;
}
static bool ecdh_shared(int curve,const uint8_t* d,const uint8_t* peer,int peerl,uint8_t* out){
    static EcCurve c; if(!ec_init(&c,curve)) return false;
    if(peerl!=1+2*c.nb||peer[0]!=4) return false;
    EcPt q,r; if(!ec_load_pub(&c,&q,peer+1,peer+1+c.nb)) return false;
    ec_mul(&c,&r,&q,d,c.nb);
    uint32_t x[EC_L],y[EC_L]; if(!ec_affine(&c,&r,x,y)) return false;
    bn_to_be(x,c.len,out,c.nb); return true;
}
#endif
