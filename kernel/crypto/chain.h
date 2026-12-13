/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef CR_CHAIN_H
#define CR_CHAIN_H
#include "x509.h"
#include "cabundle.h"
#ifdef LV_TEST_ROOT
#include "testroot.h"
#endif
/* Certificate chain validation against the embedded Mozilla roots (+ optional extra root). */
static uint32_t g_cr_today=0;                       /* YYYYMMDD, 0 = unknown (skip date checks) */
static const uint8_t* g_cr_extra_root=0; static int g_cr_extra_root_len=0;   /* optional additional trusted root (DER) */
#define TLS_MAX_CERTS 8
struct CertChain { const uint8_t* der[TLS_MAX_CERTS]; int len[TLS_MAX_CERTS]; int n; };

static bool root_key(const RootEnt& r,PubKey& k){
    k.kind=r.kind==1?PK_RSA:PK_EC; k.n=k.e=k.pt=0; k.nl=k.el=k.ptl=0; k.curve=0;
    if(r.kind==1){ k.n=CA_BLOB+r.ko; k.nl=r.kl; k.e=CA_BLOB+r.eo; k.el=r.el; }
    else { k.pt=CA_BLOB+r.ko; k.ptl=r.kl; k.curve=CA_BLOB[r.eo]==2?256:384; }
    return true;
}
static bool cert_dates_ok(const X509& c){
    if(g_cr_today<20240101) return true;
    if(c.nb_date&&g_cr_today<c.nb_date) return false;
    if(c.na_date&&g_cr_today>c.na_date) return false;
    return true;
}
/* returns 0 ok; else error code: 1 parse, 2 hostname, 3 date, 4 untrusted/bad signature */
static int tls_verify_chain(const CertChain& ch,const char* host,const uint8_t* ip4){
    static X509 certs[TLS_MAX_CERTS]; if(ch.n<1||ch.n>TLS_MAX_CERTS) return 1;
    for(int i=0;i<ch.n;i++) if(!x509_parse(ch.der[i],ch.len[i],certs[i])) return 1;
    if(!x509_host_ok(certs[0],host,ip4)) return 2;
    bool used[TLS_MAX_CERTS]; for(int i=0;i<TLS_MAX_CERTS;i++) used[i]=false;
    int cur=0; used[0]=true;
#ifdef LV_TEST_ROOT
    if(!g_cr_extra_root){ g_cr_extra_root=TEST_ROOT_DER; g_cr_extra_root_len=sizeof(TEST_ROOT_DER); }
#endif
    X509 extra; bool have_extra=g_cr_extra_root&&x509_parse(g_cr_extra_root,g_cr_extra_root_len,extra);
    for(int depth=0;depth<TLS_MAX_CERTS+1;depth++){
        const X509& c=certs[cur];
        if(!cert_dates_ok(c)) return 3;
        if(have_extra&&dn_eq(extra.subject,extra.subjectl,c.issuer,c.issuerl)&&x509_verify_with(c,extra.pk)) return 0;
        for(int i=0;i<CA_COUNT;i++){ const RootEnt& r=CA_TAB[i];
            if(!dn_eq(CA_BLOB+r.so,r.sl,c.issuer,c.issuerl)) continue;
            PubKey k; root_key(r,k); if(x509_verify_with(c,k)) return 0; }
        int nxt=-1;
        for(int j=1;j<ch.n;j++){ if(used[j]) continue; const X509& d=certs[j];
            if(!dn_eq(d.subject,d.subjectl,c.issuer,c.issuerl)) continue;
            if(d.has_bc&&!d.is_ca) continue;
            if(x509_verify_with(c,d.pk)){ nxt=j; break; } }
        if(nxt<0) return 4;
        used[nxt]=true; cur=nxt;
    }
    return 4;
}
#endif
