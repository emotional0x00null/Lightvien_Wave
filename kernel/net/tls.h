/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef TLS_H
#define TLS_H
/*
 * kernel/net/tls.h — TLS 1.2 client
 * ==================================
 * ECDHE (X25519 / P-256) key exchange, AES-128-GCM records, extended master
 * secret, full certificate-chain validation against embedded Mozilla roots,
 * hostname (SAN) checking. Cipher suites: ECDHE-RSA/ECDSA-AES128-GCM-SHA256.
 */
#include "tcp.h"
#include "../crypto/aesgcm.h"
#include "../crypto/x25519.h"
#include "../crypto/rng.h"
#include "../crypto/chain.h"

extern uint32_t ui_now_ms();

#define TLS_REC_MAX 16640
struct TlsSess {
    TCPConn* tcp; bool open; bool wr_enc, rd_enc; bool closed;
    Gcm wr, rd; uint8_t wiv[4], riv[4]; uint64_t wseq, rseq;
    Sha256 th;
};
static TlsSess g_tls;
static const char* g_tls_err="";
static uint8_t g_tls_rec[TLS_REC_MAX+64];       /* decrypted record payload */
static uint8_t g_tls_hs[40960]; static int g_tls_hs_len=0;   /* handshake reassembly buffer */
static uint8_t g_tls_wbuf[TLS_REC_MAX+64];

static bool tls_wait(TCPConn& c,int need,uint32_t ms){
    uint32_t t0=ui_now_ms();
    while(c.rx_len-c.rx_pos<need){
        if(c.got_fin||c.state==TCP_STATE_CLOSED) return false;
        if(tcp_poll_one(c)){ t0=ui_now_ms(); continue; }
        if(ui_now_ms()-t0>ms) return false;
    }
    return true;
}
static bool tls_send_raw(TlsSess& s,uint8_t type,const uint8_t* d,int n){
    /* plaintext record or GCM record depending on wr_enc */
    int off=0;
    while(n>0||off==0){
        int chunk=n>16384?16384:n; uint8_t* o=g_tls_wbuf; int ol=0;
        o[0]=type; o[1]=3; o[2]=3;
        if(!s.wr_enc){ o[3]=(uint8_t)(chunk>>8); o[4]=(uint8_t)chunk; for(int i=0;i<chunk;i++) o[5+i]=d[off+i]; ol=5+chunk; }
        else {
            uint8_t iv[12]; cr_cpy(iv,s.wiv,4); for(int i=0;i<8;i++) iv[4+i]=(uint8_t)(s.wseq>>(56-8*i));
            uint8_t aad[13]; for(int i=0;i<8;i++) aad[i]=(uint8_t)(s.wseq>>(56-8*i)); aad[8]=type; aad[9]=3; aad[10]=3; aad[11]=(uint8_t)(chunk>>8); aad[12]=(uint8_t)chunk;
            int tl=8+chunk+16; o[3]=(uint8_t)(tl>>8); o[4]=(uint8_t)tl; cr_cpy(o+5,iv+4,8);
            gcm_seal(&s.wr,iv,aad,13,d+off,chunk,o+13,o+13+chunk); s.wseq++; ol=5+tl;
        }
        if(!tcp_send(*s.tcp,(const char*)o,ol)) return false;
        off+=chunk; n-=chunk; if(n<=0) break;
    }
    return true;
}
/* returns plaintext length (>=0) with type, or -1 */
static int tls_read_record(TlsSess& s,uint8_t& type){
    TCPConn& c=*s.tcp;
    if(!tls_wait(c,5,10000)){ g_tls_err="Connection timed out"; return -1; }
    const uint8_t* h=c.rx_buf+c.rx_pos; type=h[0]; int len=(h[3]<<8)|h[4];
    if(len>TLS_REC_MAX){ g_tls_err="Bad TLS record"; return -1; }
    if(!tls_wait(c,5+len,10000)){ g_tls_err="Connection timed out"; return -1; }
    const uint8_t* b=c.rx_buf+c.rx_pos+5; int out;
    if(s.rd_enc&&type!=20){
        if(len<24){ g_tls_err="Bad TLS record"; return -1; }
        int cl=len-24; uint8_t iv[12]; cr_cpy(iv,s.riv,4); cr_cpy(iv+4,b,8);
        uint8_t aad[13]; for(int i=0;i<8;i++) aad[i]=(uint8_t)(s.rseq>>(56-8*i)); aad[8]=type; aad[9]=3; aad[10]=3; aad[11]=(uint8_t)(cl>>8); aad[12]=(uint8_t)cl;
        if(!gcm_open(&s.rd,iv,aad,13,b+8,cl,b+8+cl,g_tls_rec)){ g_tls_err="TLS record authentication failed"; return -1; }
        s.rseq++; out=cl;
    } else { for(int i=0;i<len;i++) g_tls_rec[i]=b[i]; out=len; }
    c.rx_pos+=5+len; if(c.rx_pos==c.rx_len){ c.rx_pos=0; c.rx_len=0; }
    return out;
}
static void tls_th(TlsSess& s,const uint8_t* d,int n){ sha256_update(&s.th,d,n); }
static bool tls_send_hs(TlsSess& s,uint8_t type,const uint8_t* body,int n){
    static uint8_t m[4096]; if(n+4>(int)sizeof(m)) return false;
    m[0]=type; m[1]=(uint8_t)(n>>16); m[2]=(uint8_t)(n>>8); m[3]=(uint8_t)n; for(int i=0;i<n;i++) m[4+i]=body[i];
    tls_th(s,m,n+4); return tls_send_raw(s,22,m,n+4);
}
/* Fetch next handshake message into g_tls_hs (type at [0]); returns total length or -1 */
static int tls_next_hs(TlsSess& s,bool allow_ccs=false,bool* got_ccs=0){
    for(;;){
        if(g_tls_hs_len>=4){ int bl=(g_tls_hs[1]<<16)|(g_tls_hs[2]<<8)|g_tls_hs[3];
            if(bl+4<=g_tls_hs_len) return bl+4; if(bl+4>(int)sizeof(g_tls_hs)){ g_tls_err="Handshake message too large"; return -1; } }
        uint8_t t; int n=tls_read_record(s,t); if(n<0) return -1;
        if(t==21){ g_tls_err=(n>=2&&g_tls_rec[1]==40)?"Server rejected handshake (no common cipher)":"Server sent a TLS alert"; return -1; }
        if(t==20&&allow_ccs){ if(got_ccs) *got_ccs=true; return 0; }
        if(t!=22){ g_tls_err="Unexpected TLS record"; return -1; }
        if(g_tls_hs_len+n>(int)sizeof(g_tls_hs)){ g_tls_err="Handshake message too large"; return -1; }
        for(int i=0;i<n;i++) g_tls_hs[g_tls_hs_len+i]=g_tls_rec[i]; g_tls_hs_len+=n;
    }
}
static void tls_pop_hs(int total){ int rem=g_tls_hs_len-total; for(int i=0;i<rem;i++) g_tls_hs[i]=g_tls_hs[total+i]; g_tls_hs_len=rem; }

static bool tls_verify_ske(const X509& leaf,int alg,const uint8_t* data,int dl,const uint8_t* sig,int sl){
    uint8_t h[64]; int hl,hid;
    if(alg==0x0401||alg==0x0403){ sha256(data,dl,h); hl=32; hid=1; }
    else if(alg==0x0501||alg==0x0503){ sha384(data,dl,h); hl=48; hid=2; }
    else if(alg==0x0601||alg==0x0603){ sha512(data,dl,h); hl=64; hid=3; } else return false;
    if((alg>>8)<=6&&(alg&0xff)==1){ if(leaf.pk.kind!=PK_RSA) return false; return rsa_pkcs1_verify(leaf.pk.n,leaf.pk.nl,leaf.pk.e,leaf.pk.el,hid,h,hl,sig,sl); }
    if((alg&0xff)==3){ if(leaf.pk.kind!=PK_EC||!leaf.pk.curve) return false;
        const uint8_t* p=sig; DerV seq,r,s; if(!der_next(p,sig+sl,seq)) return false; const uint8_t *sp,*se; if(!der_into(seq,0x30,sp,se)) return false;
        if(!der_next(sp,se,r)||!der_next(sp,se,s)) return false;
        return ecdsa_verify(leaf.pk.curve,leaf.pk.pt,leaf.pk.ptl,h,hl,r.v,r.n,s.v,s.n); }
    return false;
}

/* Perform the handshake on an ESTABLISHED TCP connection. host may be an IP literal (ip4 != 0). */
static bool tls_connect(TlsSess& s,TCPConn& tcp,const char* host,const uint8_t* ip4){
    s.tcp=&tcp; s.open=false; s.wr_enc=s.rd_enc=false; s.closed=false; s.wseq=s.rseq=0; g_tls_hs_len=0; g_tls_err="";
    sha256_init(&s.th);
    { uint32_t ms=ui_now_ms(); cr_rng_mix32(ms); }
    uint8_t cr[32]; cr_random(cr,32);
    /* ---- ClientHello ---- */
    static uint8_t ch[512]; int p=0;
    ch[p++]=3; ch[p++]=3; cr_cpy(ch+p,cr,32); p+=32; ch[p++]=0;
    ch[p++]=0; ch[p++]=4; ch[p++]=0xC0; ch[p++]=0x2F; ch[p++]=0xC0; ch[p++]=0x2B;
    ch[p++]=1; ch[p++]=0;
    int extlen_pos=p; p+=2; int ext_start=p;
    int hl=0; while(host[hl]) hl++;
    if(!ip4&&hl<200){ ch[p++]=0; ch[p++]=0; int l=hl+5; ch[p++]=(uint8_t)(l>>8); ch[p++]=(uint8_t)l; ch[p++]=(uint8_t)((hl+3)>>8); ch[p++]=(uint8_t)(hl+3); ch[p++]=0; ch[p++]=(uint8_t)(hl>>8); ch[p++]=(uint8_t)hl; cr_cpy(ch+p,host,hl); p+=hl; }
    { static const uint8_t ex[]={0,10,0,8,0,6,0,0x1d,0,0x17,0,0x18, 0,11,0,2,1,0, 0,13,0,12,0,10,4,1,5,1,6,1,4,3,5,3, 0,23,0,0, 0xff,1,0,1,0}; cr_cpy(ch+p,ex,sizeof ex); p+=sizeof ex; }
    ch[extlen_pos]=(uint8_t)((p-ext_start)>>8); ch[extlen_pos+1]=(uint8_t)(p-ext_start);
    if(!tls_send_hs(s,1,ch,p)){ g_tls_err="Send failed"; return false; }
    /* ---- ServerHello ---- */
    int n=tls_next_hs(s); if(n<0) return false;
    if(g_tls_hs[0]!=2||n<42){ g_tls_err="Unexpected handshake message"; return false; }
    tls_th(s,g_tls_hs,n);
    uint8_t sr[32]; cr_cpy(sr,g_tls_hs+6,32);
    if(g_tls_hs[4]!=3||g_tls_hs[5]!=3){ g_tls_err="Server does not support TLS 1.2"; return false; }
    int q=38; int sidl=g_tls_hs[q++]; q+=sidl; if(q+3>n){ g_tls_err="Bad ServerHello"; return false; }
    int suite=(g_tls_hs[q]<<8)|g_tls_hs[q+1]; q+=3;
    if(suite!=0xC02F&&suite!=0xC02B){ g_tls_err="Unsupported cipher suite"; return false; }
    bool ems=false; if(q+2<=n){ int el=(g_tls_hs[q]<<8)|g_tls_hs[q+1]; q+=2; int e=q+el; if(e>n) e=n;
        while(q+4<=e){ int t=(g_tls_hs[q]<<8)|g_tls_hs[q+1]; int l=(g_tls_hs[q+2]<<8)|g_tls_hs[q+3]; if(t==23) ems=true; q+=4+l; } }
    tls_pop_hs(n);
    /* ---- Certificate ---- */
    n=tls_next_hs(s); if(n<0) return false;
    if(g_tls_hs[0]!=11){ g_tls_err="Expected Certificate"; return false; }
    tls_th(s,g_tls_hs,n);
    static CertChain chain; chain.n=0; static uint8_t certbuf[32768]; int cb=0;
    { int total=(g_tls_hs[4]<<16)|(g_tls_hs[5]<<8)|g_tls_hs[6]; int o=7; if(total+7>n){ g_tls_err="Bad certificate list"; return false; }
      while(o+3<=7+total&&chain.n<TLS_MAX_CERTS){ int cl=(g_tls_hs[o]<<16)|(g_tls_hs[o+1]<<8)|g_tls_hs[o+2]; o+=3; if(o+cl>7+total||cb+cl>(int)sizeof(certbuf)) break;
          cr_cpy(certbuf+cb,g_tls_hs+o,cl); chain.der[chain.n]=certbuf+cb; chain.len[chain.n]=cl; chain.n++; cb+=cl; o+=cl; } }
    tls_pop_hs(n);
    if(chain.n==0){ g_tls_err="Server sent no certificate"; return false; }
    { RtcTime t=rtc_get(); g_cr_today=(uint32_t)t.year*10000+t.month*100+t.day; }
    int vr=tls_verify_chain(chain,host,ip4);
    if(vr){ g_tls_err=vr==2?"Certificate does not match the website name":vr==3?"Certificate expired or not yet valid (check the clock)":vr==1?"Malformed certificate":"Certificate is not trusted"; return false; }
    static X509 leaf; x509_parse(chain.der[0],chain.len[0],leaf);
    /* ---- ServerKeyExchange ---- */
    n=tls_next_hs(s); if(n<0) return false;
    if(g_tls_hs[0]==22){ tls_th(s,g_tls_hs,n); tls_pop_hs(n); n=tls_next_hs(s); if(n<0) return false; } /* CertificateStatus */
    if(g_tls_hs[0]!=12){ g_tls_err="Expected ServerKeyExchange"; return false; }
    tls_th(s,g_tls_hs,n);
    uint8_t srv_pub[100]; int srv_pub_l=0; int curve=0;
    { const uint8_t* b=g_tls_hs+4; int bl=n-4; if(bl<8||b[0]!=3){ g_tls_err="Unsupported key exchange"; return false; }
      curve=(b[1]<<8)|b[2]; srv_pub_l=b[3]; if(4+srv_pub_l+4>bl||srv_pub_l>(int)sizeof(srv_pub)){ g_tls_err="Bad ServerKeyExchange"; return false; }
      cr_cpy(srv_pub,b+4,srv_pub_l); int sp=4+srv_pub_l; int alg=(b[sp]<<8)|b[sp+1]; int sl=(b[sp+2]<<8)|b[sp+3];
      if(sp+4+sl>bl){ g_tls_err="Bad ServerKeyExchange"; return false; }
      static uint8_t signed_[200]; cr_cpy(signed_,cr,32); cr_cpy(signed_+32,sr,32); cr_cpy(signed_+64,b,4+srv_pub_l);
      if(!tls_verify_ske(leaf,alg,signed_,64+4+srv_pub_l,b+sp+4,sl)){ g_tls_err="Server key exchange signature is invalid"; return false; } }
    tls_pop_hs(n);
    /* ---- (CertificateRequest) / ServerHelloDone ---- */
    for(;;){ n=tls_next_hs(s); if(n<0) return false; tls_th(s,g_tls_hs,n); uint8_t t=g_tls_hs[0]; tls_pop_hs(n); if(t==14) break; if(t!=13){ g_tls_err="Unexpected handshake message"; return false; } }
    /* ---- Client key exchange ---- */
    uint8_t priv[48],cpub[97],pre[48]; int cpub_l,pre_l;
    cr_random(priv,48);
    if(curve==0x001d){
        if(srv_pub_l!=32){ g_tls_err="Bad server key"; return false; }
        x25519_base(cpub,priv); cpub_l=32; x25519(pre,priv,srv_pub); pre_l=32;
        bool z=true; for(int i=0;i<32;i++) if(pre[i]) z=false; if(z){ g_tls_err="Invalid server key"; return false; }
    } else if(curve==0x0017){
        priv[0]&=0x7f; if(priv[0]==0) priv[0]=1; /* keep below group order */
        if(!ecdh_pub(256,priv,cpub)){ g_tls_err="ECDH failed"; return false; } cpub_l=65;
        if(!ecdh_shared(256,priv,srv_pub,srv_pub_l,pre)){ g_tls_err="Invalid server key"; return false; } pre_l=32;
    } else if(curve==0x0018){
        priv[0]&=0x7f; if(priv[0]==0) priv[0]=1;
        if(!ecdh_pub(384,priv,cpub)){ g_tls_err="ECDH failed"; return false; } cpub_l=97;
        if(!ecdh_shared(384,priv,srv_pub,srv_pub_l,pre)){ g_tls_err="Invalid server key"; return false; } pre_l=48;
    } else { g_tls_err="Unsupported curve"; return false; }
    { uint8_t body[110]; body[0]=(uint8_t)cpub_l; cr_cpy(body+1,cpub,cpub_l); if(!tls_send_hs(s,16,body,1+cpub_l)){ g_tls_err="Send failed"; return false; } }
    uint8_t master[48]; uint8_t seed[64];
    if(ems){ uint8_t sh[32]; Sha256 c=s.th; sha256_final(&c,sh); tls_prf(pre,pre_l,"extended master secret",sh,32,master,48); }
    else { cr_cpy(seed,cr,32); cr_cpy(seed+32,sr,32); tls_prf(pre,pre_l,"master secret",seed,64,master,48); }
    { cr_cpy(seed,sr,32); cr_cpy(seed+32,cr,32); uint8_t kb[40]; tls_prf(master,48,"key expansion",seed,64,kb,40);
      gcm_init(&s.wr,kb); gcm_init(&s.rd,kb+16); cr_cpy(s.wiv,kb+32,4); cr_cpy(s.riv,kb+36,4); }
    cr_set(pre,0,48); cr_set(priv,0,48);
    { uint8_t ccs=1; if(!tls_send_raw(s,20,&ccs,1)){ g_tls_err="Send failed"; return false; } s.wr_enc=true; s.wseq=0; }
    { uint8_t hh[32]; Sha256 c=s.th; sha256_final(&c,hh); uint8_t vd[12]; tls_prf(master,48,"client finished",hh,32,vd,12);
      if(!tls_send_hs(s,20,vd,12)){ g_tls_err="Send failed"; return false; } }
    /* ---- server CCS + Finished ---- */
    { bool ccs=false; int r=tls_next_hs(s,true,&ccs); if(r<0) return false; if(!ccs){ g_tls_err="Expected ChangeCipherSpec"; return false; }
      s.rd_enc=true; s.rseq=0; }
    { n=tls_next_hs(s); if(n<0) return false; if(g_tls_hs[0]!=20||n!=16){ g_tls_err="Bad Finished"; return false; }
      uint8_t hh[32]; Sha256 c=s.th; sha256_final(&c,hh); uint8_t vd[12]; tls_prf(master,48,"server finished",hh,32,vd,12);
      if(!cr_eq(vd,g_tls_hs+4,12)){ g_tls_err="Server Finished verification failed"; return false; } tls_pop_hs(n); }
    cr_set(master,0,48);
    s.open=true; return true;
}
static bool tls_send(TlsSess& s,const uint8_t* d,int n){ return s.open&&tls_send_raw(s,23,d,n); }
static void tls_close(TlsSess& s){ if(s.open&&!s.closed){ uint8_t a[2]={1,0}; tls_send_raw(s,21,a,2); } s.open=false; s.closed=true; }

/* Read decrypted application data into out until the HTTP response looks complete,
 * the peer closes, or the buffer is full. Returns bytes read. */
static bool http_buf_complete(const uint8_t* b,int n){
    int he=-1; for(int i=0;i+3<n;i++) if(b[i]=='\r'&&b[i+1]=='\n'&&b[i+2]=='\r'&&b[i+3]=='\n'){ he=i+4; break; }
    if(he<0) return false;
    int cl=-1; bool chunked=false;
    for(int i=0;i<he;){ int e=i; while(e<he&&b[e]!='\r'&&b[e]!='\n') e++; int len=e-i;
        auto low=[&](int k){ char c=(char)b[i+k]; return (c>='A'&&c<='Z')?(char)(c+32):c; };
        static const char* cln="content-length:"; bool m=len>15; for(int k=0;m&&k<15;k++) if(low(k)!=cln[k]) m=false;
        if(m){ int pp=i+15; while(pp<e&&b[pp]==' ') pp++; int v=0; while(pp<e&&b[pp]>='0'&&b[pp]<='9') v=v*10+(b[pp++]-'0'); cl=v; }
        static const char* te="transfer-encoding:"; bool m2=len>18; for(int k=0;m2&&k<18;k++) if(low(k)!=te[k]) m2=false;
        if(m2){ for(int k=18;k+6<=len;k++){ if(low(k)=='c'&&low(k+1)=='h'&&low(k+2)=='u'&&low(k+3)=='n') chunked=true; } }
        while(e<he&&(b[e]=='\r'||b[e]=='\n')) e++; if(e<=i) break; i=e; }
    if(cl>=0) return n-he>=cl;
    if(chunked) return n>=5&&b[n-5]=='0'&&b[n-4]=='\r'&&b[n-3]=='\n'&&b[n-2]=='\r'&&b[n-1]=='\n';
    return false;
}
static int tls_recv_http(TlsSess& s,uint8_t* out,int max){
    int total=0;
    for(;;){
        uint8_t t; int n=tls_read_record(s,t);
        if(n<0){ if(total>0&&(s.tcp->got_fin||s.tcp->state==TCP_STATE_CLOSED)) { g_tls_err=""; } break; }
        if(t==21){ s.closed=true; break; }
        if(t!=23) continue;
        int m=n; if(total+m>max) m=max-total; for(int i=0;i<m;i++) out[total+i]=g_tls_rec[i]; total+=m;
        if(total>=max||http_buf_complete(out,total)) break;
    }
    return total;
}
#endif
