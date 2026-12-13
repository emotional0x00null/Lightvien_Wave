/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_X509_H
#define CR_X509_H
#include "bignum.h"
/* Minimal X.509 (DER) parser + signature / chain / hostname validation. */

struct DerV { const uint8_t* v; int n; int tag; const uint8_t* all; int alln; };
/* Parse one TLV at p (must be < end). Advances p past it. */
static bool der_next(const uint8_t*& p,const uint8_t* end,DerV& o){
    if(p>=end||end-p<2) return false;
    const uint8_t* s=p; int tag=*p++; int l=*p++;
    if(l&0x80){ int nb=l&0x7f; if(nb<1||nb>3||end-p<nb) return false; l=0; for(int i=0;i<nb;i++) l=(l<<8)|*p++; }
    if(l<0||end-p<l) return false;
    o.tag=tag; o.v=p; o.n=l; o.all=s; o.alln=(int)(p+l-s); p+=l; return true;
}
static bool der_into(const DerV& d,int tag,const uint8_t*& p,const uint8_t*& end){
    if(d.tag!=tag) return false; p=d.v; end=d.v+d.n; return true;
}

#define PK_NONE 0
#define PK_RSA 1
#define PK_EC 2
struct PubKey { int kind; const uint8_t *n,*e; int nl,el; int curve; const uint8_t* pt; int ptl; };

struct X509 {
    const uint8_t* tbs; int tbsl;
    const uint8_t* issuer; int issuerl;
    const uint8_t* subject; int subjectl;
    int sigalg; /* 1..3 rsa sha256/384/512, 11..13 ecdsa sha256/384/512, 99 sha1/unsupported */
    const uint8_t* sig; int sigl;
    PubKey pk;
    const uint8_t* san; int sanl;
    bool has_bc,is_ca; 
    uint32_t nb_date,na_date; /* YYYYMMDD */
};
static bool oid_is(const DerV& d,const uint8_t* o,int n){ if(d.tag!=6||d.n!=n) return false; for(int i=0;i<n;i++) if(d.v[i]!=o[i]) return false; return true; }
static int x509_sigalg(const DerV& seq){
    const uint8_t *p,*e; if(!der_into(seq,0x30,p,e)) return 0; DerV o; if(!der_next(p,e,o)) return 0;
    static const uint8_t r256[]={0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0b},r384[]={0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0c},r512[]={0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0d},r1[]={0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x05};
    static const uint8_t e256[]={0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x02},e384[]={0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x03},e512[]={0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x04};
    if(oid_is(o,r256,9)) return 1; if(oid_is(o,r384,9)) return 2; if(oid_is(o,r512,9)) return 3;
    if(oid_is(o,e256,8)) return 11; if(oid_is(o,e384,8)) return 12; if(oid_is(o,e512,8)) return 13;
    (void)r1; return 99;
}
static uint32_t x509_date(const DerV& t){
    /* UTCTime YYMMDDhhmmssZ (0x17) or GeneralizedTime YYYYMMDD... (0x18) */
    int i=0,y; auto dd=[&](int k){ return (t.v[k]-'0')*10+(t.v[k+1]-'0'); };
    if(t.tag==0x17&&t.n>=6){ int yy=dd(0); y=yy>=50?1900+yy:2000+yy; i=2; }
    else if(t.tag==0x18&&t.n>=8){ y=dd(0)*100+dd(2); i=4; } else return 0;
    return (uint32_t)(y*10000+dd(i)*100+dd(i+2));
}
static bool x509_parse(const uint8_t* der,int len,X509& c){
    cr_set(&c,0,sizeof(c));
    const uint8_t* p=der; const uint8_t* end=der+len; DerV cert; if(!der_next(p,end,cert)) return false;
    const uint8_t *cp,*ce; if(!der_into(cert,0x30,cp,ce)) return false;
    DerV tbs,sa,sv; if(!der_next(cp,ce,tbs)||!der_next(cp,ce,sa)||!der_next(cp,ce,sv)) return false;
    c.tbs=tbs.all; c.tbsl=tbs.alln; c.sigalg=x509_sigalg(sa);
    if(sv.tag!=3||sv.n<2) return false; c.sig=sv.v+1; c.sigl=sv.n-1;
    const uint8_t *tp,*te; if(!der_into(tbs,0x30,tp,te)) return false;
    DerV f; if(!der_next(tp,te,f)) return false;
    if(f.tag==0xA0){ if(!der_next(tp,te,f)) return false; } /* version consumed; f = serial */
    DerV isa,iss,val,sub,spki;
    if(!der_next(tp,te,isa)||!der_next(tp,te,iss)||!der_next(tp,te,val)||!der_next(tp,te,sub)||!der_next(tp,te,spki)) return false;
    c.issuer=iss.all; c.issuerl=iss.alln; c.subject=sub.all; c.subjectl=sub.alln;
    { const uint8_t *vp,*ve; if(der_into(val,0x30,vp,ve)){ DerV a,b; if(der_next(vp,ve,a)&&der_next(vp,ve,b)){ c.nb_date=x509_date(a); c.na_date=x509_date(b); } } }
    /* SPKI */
    { const uint8_t *sp,*se; if(!der_into(spki,0x30,sp,se)) return false; DerV alg,bits; if(!der_next(sp,se,alg)||!der_next(sp,se,bits)||bits.tag!=3||bits.n<2) return false;
      const uint8_t *ap,*ae; if(!der_into(alg,0x30,ap,ae)) return false; DerV o,par; if(!der_next(ap,ae,o)) return false;
      static const uint8_t rsa[]={0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x01},ecpk[]={0x2a,0x86,0x48,0xce,0x3d,0x02,0x01},p256[]={0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07},p384[]={0x2b,0x81,0x04,0x00,0x22};
      if(oid_is(o,rsa,9)){
          const uint8_t *kp,*ke; DerV seq; const uint8_t* bp=bits.v+1; const uint8_t* be=bits.v+bits.n;
          if(!der_next(bp,be,seq)||!der_into(seq,0x30,kp,ke)) return false; DerV n,e; if(!der_next(kp,ke,n)||!der_next(kp,ke,e)||n.tag!=2||e.tag!=2) return false;
          c.pk.kind=PK_RSA; c.pk.n=n.v; c.pk.nl=n.n; c.pk.e=e.v; c.pk.el=e.n;
      } else if(oid_is(o,ecpk,7)){
          if(!der_next(ap,ae,par)) return false;
          c.pk.kind=PK_EC; c.pk.curve=oid_is(par,p256,8)?256:oid_is(par,p384,5)?384:0; c.pk.pt=bits.v+1; c.pk.ptl=bits.n-1;
      }
    }
    /* extensions [3] */
    while(tp<te){ DerV x; if(!der_next(tp,te,x)) break; if(x.tag!=0xA3) continue;
        const uint8_t *xp,*xe; if(!der_into(x,0xA3,xp,xe)) break; DerV seq; if(!der_next(xp,xe,seq)) break; const uint8_t *sp,*se; if(!der_into(seq,0x30,sp,se)) break;
        while(sp<se){ DerV ext; if(!der_next(sp,se,ext)) break; const uint8_t *ep,*ee; if(!der_into(ext,0x30,ep,ee)) break;
            DerV oid,nxt; if(!der_next(ep,ee,oid)) break; if(!der_next(ep,ee,nxt)) break; if(nxt.tag==1){ if(!der_next(ep,ee,nxt)) break; } /* critical flag */
            if(nxt.tag!=4) continue;
            if(oid.tag==6&&oid.n==3&&oid.v[0]==0x55&&oid.v[1]==0x1d){
                if(oid.v[2]==0x11){ c.san=nxt.v; c.sanl=nxt.n; }
                else if(oid.v[2]==0x13){ c.has_bc=true; const uint8_t *bp,*be; DerV b; const uint8_t* q=nxt.v; if(der_next(q,nxt.v+nxt.n,b)&&der_into(b,0x30,bp,be)){ DerV fl; if(der_next(bp,be,fl)&&fl.tag==1&&fl.n==1&&fl.v[0]) c.is_ca=true; } }
            } }
    }
    return c.pk.kind!=PK_NONE;
}
static bool x509_verify_with(const X509& c,const PubKey& k){
    if(c.sigalg==99||c.sigalg==0) return false;
    uint8_t h[64]; int hl; int hid=c.sigalg%10; 
    if(hid==1){ sha256(c.tbs,c.tbsl,h); hl=32; } else if(hid==2){ sha384(c.tbs,c.tbsl,h); hl=48; } else { sha512(c.tbs,c.tbsl,h); hl=64; }
    if(c.sigalg<10){ if(k.kind!=PK_RSA) return false; return rsa_pkcs1_verify(k.n,k.nl,k.e,k.el,hid,h,hl,c.sig,c.sigl); }
    if(k.kind!=PK_EC||k.curve==0) return false;
    const uint8_t* p=c.sig; DerV seq,r,s; if(!der_next(p,c.sig+c.sigl,seq)) return false; const uint8_t *sp,*se; if(!der_into(seq,0x30,sp,se)) return false;
    if(!der_next(sp,se,r)||!der_next(sp,se,s)||r.tag!=2||s.tag!=2) return false;
    return ecdsa_verify(k.curve,k.pt,k.ptl,h,hl,r.v,r.n,s.v,s.n);
}
static bool dn_eq(const uint8_t* a,int al,const uint8_t* b,int bl){ return al==bl&&cr_eq(a,b,al); }

/* Hostname / IP matching against SAN */
static bool host_match_pat(const uint8_t* pat,int pl,const char* host){
    int hl=0; while(host[hl]) hl++;
    auto lc=[](int c){ return (c>='A'&&c<='Z')?c+32:c; };
    if(pl>2&&pat[0]=='*'&&pat[1]=='.'){
        int dot=0; while(dot<hl&&host[dot]!='.') dot++; if(dot>=hl||dot==0) return false;
        const char* rest=host+dot; int rl=hl-dot; if(rl!=pl-1) return false;
        for(int i=0;i<rl;i++) if(lc((uint8_t)rest[i])!=lc(pat[1+i])) return false; return true;
    }
    if(pl!=hl) return false; for(int i=0;i<pl;i++) if(lc(pat[i])!=lc((uint8_t)host[i])) return false; return true;
}
static bool x509_host_ok(const X509& c,const char* host,const uint8_t* ip4 /* or null */){
    if(!c.san) return false;
    const uint8_t* p=c.san; DerV seq; if(!der_next(p,c.san+c.sanl,seq)) return false; const uint8_t *sp,*se; if(!der_into(seq,0x30,sp,se)) return false;
    while(sp<se){ DerV g; if(!der_next(sp,se,g)) break;
        if(g.tag==0x82&&!ip4&&host_match_pat(g.v,g.n,host)) return true;
        if(g.tag==0x87&&ip4&&g.n==4&&cr_eq(g.v,ip4,4)) return true; }
    return false;
}
#endif
