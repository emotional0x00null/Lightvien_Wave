/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef HTTP_H
#define HTTP_H
/*
 * kernel/net/http.h — HTTP/1.0 Client
 * =====================================
 * GET isteği gönder, yanıtı al, header'ı ayır.
 * DNS: Basit UDP DNS lookup.
 */
#include "tcp.h"
#include "tls.h"

/* ── DNS lookup ── */
static int dns_skip_name(const uint8_t* b,int pos,int end){
    while(pos<end){ uint8_t l=b[pos]; if(l==0) return pos+1; if((l&0xC0)==0xC0) return pos+2; pos+=l+1; }
    return -1;
}
/* One query to `server`; returns IPv4 (network order) or 0. *rcode = DNS RCODE or -1 on timeout. */
static IP4 dns_query_once(const char* hostname,IP4 server,uint16_t id,int* rcode){
    uint8_t pkt[512]; int off=14; *rcode=-1;
    EthFrame* eth=(EthFrame*)pkt; eth->dst=MAC_BROADCAST; eth->src=g_net.my_mac; eth->type=htons(ETH_TYPE_IP);
    IPHeader* ip=(IPHeader*)(pkt+off);
    ip->ver_ihl=0x45;ip->dscp=0;ip->total_len=0;ip->id=htons(g_net.ip_id++);ip->flags_frag=htons(0x4000);
    ip->ttl=64;ip->protocol=IP_PROTO_UDP;ip->checksum=0;ip->src=g_net.my_ip;ip->dst=server; off+=20;
    UDPHeader* udp=(UDPHeader*)(pkt+off); udp->src_port=htons(53001);udp->dst_port=htons(53);udp->checksum=0; off+=8;
    DNSHeader* dns=(DNSHeader*)(pkt+off); dns->id=htons(id);dns->flags=htons(0x0100);dns->qdcount=htons(1);dns->ancount=0;dns->nscount=0;dns->arcount=0; off+=12;
    const char* h=hostname;
    while(*h){ const char* dot=h;while(*dot&&*dot!='.') dot++; int llen=(int)(dot-h); if(llen<=0||llen>63||off+llen>480) return 0;
        pkt[off++]=(uint8_t)llen; for(int i=0;i<llen;i++) pkt[off++]=(uint8_t)h[i]; h=dot+(*dot?1:0); if(!*dot) break; }
    pkt[off++]=0; pkt[off++]=0;pkt[off++]=1; pkt[off++]=0;pkt[off++]=1;
    udp->length=htons((uint16_t)(off-14-20)); ip->total_len=htons((uint16_t)(off-14)); ip->checksum=ip_checksum(ip,20);
    /* next hop: the DNS server itself if on-link, else the gateway */
    IP4 hop=((server&g_net.subnet)==(g_net.my_ip&g_net.subnet))?server:g_net.gateway_ip;
    do_arp(hop); MAC* m=arp_lookup(hop); if(m) eth->dst=*m;
    if(g_e1000.ready)g_e1000.send(pkt,(uint16_t)off); else if(g_rtl.ready)g_rtl.send(pkt,(uint16_t)off);
    for(uint32_t t0=ui_now_ms();ui_now_ms()-t0<1800;){
        uint16_t plen; uint8_t* p=g_e1000.ready?g_e1000.recv(plen):nullptr;
        if(!p&&g_rtl.ready)p=g_rtl.recv(plen);
        if(!p||plen<14+20+8+12) continue;
        if(htons(((EthFrame*)p)->type)!=ETH_TYPE_IP) continue;
        IPHeader* iph=(IPHeader*)(p+14); if(iph->protocol!=IP_PROTO_UDP) continue;
        int ihl=(iph->ver_ihl&0x0F)*4; if(ihl<20||14+ihl+8+12>plen) continue;
        UDPHeader* uh=(UDPHeader*)(p+14+ihl);
        if(htons(uh->dst_port)!=53001||htons(uh->src_port)!=53) continue;
        const uint8_t* d=p+14+ihl+8; int dl=plen-(14+ihl+8);
        if(((d[0]<<8)|d[1])!=id) continue;
        *rcode=d[3]&0x0F; int qd=(d[4]<<8)|d[5], an=(d[6]<<8)|d[7];
        int pos=12;
        for(int q=0;q<qd;q++){ pos=dns_skip_name(d,pos,dl); if(pos<0) return 0; pos+=4; }
        for(int a=0;a<an;a++){
            pos=dns_skip_name(d,pos,dl); if(pos<0||pos+10>dl) return 0;
            int type=(d[pos]<<8)|d[pos+1]; int rdl=(d[pos+8]<<8)|d[pos+9]; pos+=10;
            if(pos+rdl>dl) return 0;
            if(type==1&&rdl==4) return *(const IP4*)(d+pos);
            pos+=rdl; }
        return 0;
    }
    return 0;
}
static IP4 dns_resolve(const char* hostname){
    uint8_t lit[4];
    {   /* dotted-quad literal */
        int bi=0,val=0,dg=0; bool ok=true; for(int i=0;;i++){ char c=hostname[i];
            if(c>='0'&&c<='9'){ val=val*10+(c-'0'); dg++; if(val>255||dg>3){ok=false;break;} }
            else if(c=='.'||c==0){ if(!dg||bi>3){ok=false;break;} lit[bi++]=(uint8_t)val; val=0; dg=0; if(c==0) break; }
            else { ok=false; break; } }
        if(ok&&bi==4) return IP4_MAKE(lit[0],lit[1],lit[2],lit[3]);
    }
    IP4 servers[3]={g_net.dns_ip,IP4_MAKE(1,1,1,1),IP4_MAKE(8,8,8,8)};
    bool nx=false; static uint16_t qid=0x4a00; 
    for(int si=0;si<3;si++){
        if(si>0&&servers[si]==servers[0]) continue;
        for(int attempt=0;attempt<2;attempt++){
            int rc; IP4 r=dns_query_once(hostname,servers[si],++qid,&rc);
            if(r) return r;
            if(rc==3){ nx=true; break; }          /* NXDOMAIN: authoritative, don't retry */
            if(rc>=0&&rc!=0) break;               /* server error: try next server */
        }
        if(nx) break;
    }
    g_tls_err=nx?"No such website (the name could not be found)":"DNS lookup failed (could not reach a DNS server)";
    return 0;
}

/* dotted-quad literal? */
static bool http_ip_literal(const char* h,uint8_t out[4]){
    int bi=0; int val=0; int digits=0;
    for(int i=0;;i++){
        char c=h[i];
        if(c>='0'&&c<='9'){ val=val*10+(c-'0'); digits++; if(val>255||digits>3) return false; }
        else if(c=='.'||c==0){ if(!digits||bi>3) return false; out[bi++]=(uint8_t)val; val=0; digits=0; if(c==0) break; }
        else return false;
    }
    return bi==4;
}

/* HTTP yanıt yapısı */
struct HTTPResponse {
    int      status;           /* 200, 404 vs. */
    char     content_type[64];
    char     location[256];    /* redirect destination (HTTP only) */
    int      content_length;
    char*    body;             /* rx_buf içinde */
    int      body_len;
    bool     ok;
};

/* URL parser */
struct ParsedURL {
    char host[128];
    char path[256];
    uint16_t port;
    bool tls;
};

static bool parse_url(const char* url, ParsedURL& out){
    out.port=80; out.tls=false;
    out.path[0]='/'; out.path[1]=0;
    if(!(url[0]=='h'&&url[1]=='t'&&url[2]=='t'&&url[3]=='p'))return false;
    const char* p=url+4;
    if(*p=='s'){ out.tls=true; out.port=443; p++; }
    if(!(p[0]==':'&&p[1]=='/'&&p[2]=='/')) return false;
    p+=3;
    /* host */
    int hi=0;
    while(*p&&*p!='/'&&*p!=':'&&*p!='?'&&*p!='#'&&hi<127) out.host[hi++]=*p++;
    out.host[hi]=0;
    if(!hi)return false;
    /* port */
    if(*p==':'){
        p++;uint32_t port=0;int digits=0;
        while(*p>='0'&&*p<='9'){
            digits++;port=port*10+(uint32_t)(*p++-'0');
            if(port>65535)return false;
        }
        if(!digits||port==0)return false;
        out.port=(uint16_t)port;
    }
    /* path */
    if(*p=='/'){
        int pi=0;
        while(*p&&*p!='#'&&pi<255) out.path[pi++]=*p++;
        out.path[pi]=0;
    }else if(*p=='?'){
        int pi=0;out.path[pi++]='/';
        while(*p&&*p!='#'&&pi<255)out.path[pi++]=*p++;
        out.path[pi]=0;
    }
    return true;
}

static bool http_header_is(const char* line,int len,const char* name){
    int i=0;while(name[i]){
        if(i>=len)return false;
        char c=line[i];if(c>='A'&&c<='Z')c=(char)(c-'A'+'a');
        if(c!=name[i])return false;i++;
    }
    return i<len&&line[i]==':';
}

/* Decode HTTP/1.1 chunk framing in place. The TCP receive buffer already
 * owns the response, and output never advances beyond input, so compaction is
 * safe without allocating a second page-sized buffer. Returns -1 for a
 * truncated or malformed chunk stream. */
static int http_decode_chunked(char* body,int length){
    int read=0,write=0;
    for(;;){
        int line_end=read;
        while(line_end+1<length && !(body[line_end]=='\r'&&body[line_end+1]=='\n'))
            line_end++;
        if(line_end+1>=length) return -1;

        int p=read, digits=0;
        uint32_t chunk=0;
        while(p<line_end && body[p]!=';'){
            char c=body[p++]; uint8_t v;
            if(c>='0'&&c<='9') v=(uint8_t)(c-'0');
            else if(c>='a'&&c<='f') v=(uint8_t)(c-'a'+10);
            else if(c>='A'&&c<='F') v=(uint8_t)(c-'A'+10);
            else return -1;
            if(chunk>((uint32_t)length-v)/16u) return -1;
            chunk=chunk*16u+v; digits++;
        }
        if(!digits) return -1;
        read=line_end+2;

        if(chunk==0){
            /* A zero chunk is followed by zero or more trailer lines and an
             * empty line. Trailer contents are intentionally ignored. */
            for(;;){
                int trailer_end=read;
                while(trailer_end+1<length && !(body[trailer_end]=='\r'&&body[trailer_end+1]=='\n'))
                    trailer_end++;
                if(trailer_end+1>=length) return -1;
                if(trailer_end==read) return write;
                read=trailer_end+2;
            }
        }

        if(chunk>(uint32_t)(length-read) || read+(int)chunk+2>length) return -1;
        for(uint32_t i=0;i<chunk;i++) body[write++]=body[read++];
        if(body[read]!='\r'||body[read+1]!='\n') return -1;
        read+=2;
    }
}

/* ── HTTP GET ── */
static HTTPResponse http_get(const char* url, TCPConn& conn,int redirects=0){
    HTTPResponse resp={};
    g_tls_err="";
    if(redirects>3)return resp;

    ParsedURL pu;
    if(!parse_url(url,pu)) return resp;

    /* DNS */
    IP4 server_ip=dns_resolve(pu.host);
    if(!server_ip) return resp;

    /* TCP connect */
    if(!tcp_connect(conn,server_ip,pu.port)){ g_tls_err="Could not connect to the server"; return resp; }
    uint8_t ipl[4]; bool is_ip=http_ip_literal(pu.host,ipl);
    if(pu.tls){
        if(!tls_connect(g_tls,conn,pu.host,is_ip?ipl:0)){ tcp_close(conn); return resp; }
    }

    /* HTTP GET isteği */
    char req[512];
    int rlen=0;
    auto ra=[&](const char* s){while(*s&&rlen<510)req[rlen++]=*s++;};
    ra("GET "); ra(pu.path); ra(pu.tls?" HTTP/1.1\r\n":" HTTP/1.0\r\n");
    ra("Host: "); ra(pu.host);
    if(pu.port!=(pu.tls?443:80)){
        /* Non-default ports also belong in the HTTP Host header. */
        int v=pu.port;char digits[6];int dn=0;
        do{digits[dn++]=(char)('0'+v%10);v/=10;}while(v&&dn<5);
        ra(":");while(dn)req[rlen++]=digits[--dn];
    }
    ra("\r\n");
    ra("User-Agent: LightSurf/1.0\r\n");
    ra("Accept: */*\r\n");
    ra("Accept-Encoding: identity\r\n");
    ra("Connection: close\r\n");
    ra("\r\n");

    int bytes;
    if(pu.tls){
        static uint8_t plain[CFS_MAX_FILE_SIZE+4096];
        if(!tls_send(g_tls,(const uint8_t*)req,rlen)){ g_tls_err="Send failed"; tcp_close(conn); return resp; }
        bytes=tls_recv_http(g_tls,plain,(int)sizeof(plain));
        tls_close(g_tls); tcp_close(conn);
        if(bytes<=0){ if(!g_tls_err[0]) g_tls_err="No response from the server"; return resp; }
#ifdef LV_NETTEST
        { extern void dbg_hex(const char*,int,const uint8_t*,int); dbg_hex("tls-plain",bytes,plain,24); }
#endif
        for(int i=0;i<bytes;i++) conn.rx_buf[i]=plain[i];
        conn.rx_len=bytes; conn.rx_pos=0;
    } else {
        if(!tcp_send(conn,req,rlen)){tcp_close(conn);return resp;}
        /* Yanıt al */
        bytes=tcp_recv(conn);
        if(bytes<=0){ g_tls_err="The server did not answer"; tcp_close(conn);return resp;}
    }

    /* Header parse */
    char* buf=(char*)conn.rx_buf;
    /* Parse the status line using the received byte count; TCP does not
     * promise a NUL terminator, so scanning for one could walk past rx_buf. */
    int status_end=0;
    while(status_end+1<bytes && !(buf[status_end]=='\r'&&buf[status_end+1]=='\n'))
        status_end++;
    if(status_end+1>=bytes || status_end<12 ||
       buf[0]!='H'||buf[1]!='T'||buf[2]!='T'||buf[3]!='P'||buf[4]!='/'){
        g_tls_err="The server sent an invalid HTTP response"; tcp_close(conn);return resp;
    }
    int si=0;while(si<status_end&&buf[si]!=' ')si++;
    while(si<status_end&&buf[si]==' ')si++;
    if(si+3>status_end || buf[si]<'0'||buf[si]>'9' ||
       buf[si+1]<'0'||buf[si+1]>'9' || buf[si+2]<'0'||buf[si+2]>'9'){
        tcp_close(conn);return resp;
    }
    resp.status=(buf[si]-'0')*100+(buf[si+1]-'0')*10+(buf[si+2]-'0');
    /* Header biter: \r\n\r\n */
    char* body=buf;bool found_body=false;
    for(int i=0;i<bytes-3;i++){
        if(buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n'){
            body=buf+i+4;found_body=true;break;
        }
    }
    if(!found_body){tcp_close(conn);return resp;}
    int header_end=(int)(body-buf);bool chunked=false;
    for(int i=0;i<header_end;){
        int e=i;while(e<header_end&&buf[e]!='\r'&&buf[e]!='\n')e++;
        int len=e-i;
        if(http_header_is(buf+i,len,"content-length")){
            int p=i+15;while(p<e&&(buf[p]==' '||buf[p]=='\t'))p++;
            int n=0;while(p<e&&buf[p]>='0'&&buf[p]<='9'){
                if(n>(CFS_MAX_FILE_SIZE+4096)/10){n=CFS_MAX_FILE_SIZE+4097;break;}
                n=n*10+buf[p++]-'0';
            }
            resp.content_length=n;
        }else if(http_header_is(buf+i,len,"content-type")){
            int p=i+13;while(p<e&&(buf[p]==' '||buf[p]=='\t'))p++;
            int n=0;while(p<e&&buf[p]!=';'&&n<(int)sizeof(resp.content_type)-1)
                resp.content_type[n++]=buf[p++];
            resp.content_type[n]=0;
        }else if(http_header_is(buf+i,len,"location")){
            int p=i+9;while(p<e&&(buf[p]==' '||buf[p]=='\t'))p++;
            int n=0;while(p<e&&n<(int)sizeof(resp.location)-1)resp.location[n++]=buf[p++];
            while(n>0&&(resp.location[n-1]==' '||resp.location[n-1]=='\t'))n--;
            resp.location[n]=0;
        }else if(http_header_is(buf+i,len,"transfer-encoding")){
            for(int p=i;p+6<e;p++){
                char c[7];for(int k=0;k<7;k++){c[k]=buf[p+k];if(c[k]>='A'&&c[k]<='Z')c[k]=(char)(c[k]-'A'+'a');}
                if(c[0]=='c'&&c[1]=='h'&&c[2]=='u'&&c[3]=='n'&&c[4]=='k'&&c[5]=='e'&&c[6]=='d')chunked=true;
            }
        }
        while(e<header_end&&(buf[e]=='\r'||buf[e]=='\n'))e++;
        if(e<=i)break;i=e;
    }
    resp.body=body;
    resp.body_len=(int)(bytes-(body-buf));
    if(resp.body_len<0) resp.body_len=0;
    if(chunked){
        resp.body_len=http_decode_chunked(resp.body,resp.body_len);
        if(resp.body_len<0){tcp_close(conn);return HTTPResponse{};}
    }
    resp.ok=(resp.status>=200&&resp.status<300 &&
             (resp.content_length<=0 || resp.body_len==resp.content_length));
    tcp_close(conn);
    if((resp.status==301||resp.status==302||resp.status==303||
        resp.status==307||resp.status==308)&&resp.location[0]&&redirects<3){
        char next[512];int n=0;
        auto append=[&](const char* s){while(*s&&n<(int)sizeof(next)-1)next[n++]=*s++;};
        const char* loc=resp.location;
        if(loc[0]=='h'&&loc[1]=='t'&&loc[2]=='t'&&loc[3]=='p'){
            append(loc);
        }else if(loc[0]=='/'&&loc[1]=='/'){
            append(pu.tls?"https:":"http:");append(loc);
        }else{
            append(pu.tls?"https://":"http://");append(pu.host);
            if(pu.port!=(pu.tls?443:80)){append(":");char digits[6];int dn=0,v=pu.port;
                do{digits[dn++]=(char)('0'+v%10);v/=10;}while(v&&dn<5);
                while(dn)next[n++]=digits[--dn];}
            if(loc[0]!='/'){
                int last=0;for(int k=0;pu.path[k];k++)if(pu.path[k]=='/')last=k;
                for(int k=0;k<=last;k++)if(n<(int)sizeof(next)-1)next[n++]=pu.path[k];
            }
            append(loc);
        }
        next[n]=0;
        return http_get(next,conn,redirects+1);
    }
    return resp;
}

#endif
