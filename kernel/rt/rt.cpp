/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
/*
 * kernel/rt/rt.cpp — tiny C/C++ runtime for the ported web engine (litehtml, gumbo, libstdc++ pieces).
 * Provides: malloc family (arena taken from the page allocator), operator new/delete, string.h, ctype, snprintf, math, C++ ABI stubs.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <new>
extern "C" {
void lh_serial(const char* s);   /* provided by shell.cpp */
void lh_panic(const char* why);   /* provided by shell.cpp */
}

/* ------------------------------------------------------------------ allocator */
extern "C" uint64_t page_alloc_contig(uint32_t frames,uint64_t min_addr);
extern "C" void page_free_frame(uint64_t address);
extern "C" uint32_t page_allocator_free_count(void);
static uint8_t* g_arena=0; static size_t g_arena_sz=0; /* carved from the page allocator on first use, above the NIC DMA area */
/* Allocations made while global constructors run live for the whole kernel lifetime, so they come from
 * a small permanent region that is never released (the big arena is handed back when the browser is idle). */
static uint8_t g_boot[768*1024] __attribute__((aligned(16))); static size_t g_boot_used=0; static bool g_ctor_phase=false;
static inline bool in_boot(const void* p){ return (const uint8_t*)p>=g_boot && (const uint8_t*)p<g_boot+sizeof g_boot; }
extern "C" void rt_ctor_phase(int on){ g_ctor_phase=on; }
extern "C" unsigned long rt_boot_used(void){ return g_boot_used; }
static void* g_oom_jmp[5]; static bool g_oom_armed=false;
struct Blk { size_t prev; size_t size; };            /* size: low bit = used */
struct FBlk { size_t prev; size_t size; FBlk* nx; FBlk* pv; };
#define NBINS 128
static FBlk* g_bins[NBINS]; static bool g_rt_init=false; static uint8_t* g_end; static size_t g_used_bytes=0;
static inline size_t bsize(const Blk* b){ return b->size&~(size_t)1; }
static inline bool bused(const Blk* b){ return b->size&1; }
static int bin_of(size_t s){
    if(s<1024) return (int)(s>>4);
    int l=63-__builtin_clzl(s); int idx=64+(l-10)*4+(int)((s>>(l-2))&3); return idx<NBINS?idx:NBINS-1;
}
static void bin_add(FBlk* b){ int i=bin_of(bsize((Blk*)b)); b->pv=0; b->nx=g_bins[i]; if(g_bins[i]) g_bins[i]->pv=b; g_bins[i]=b; }
static void bin_del(FBlk* b){ int i=bin_of(bsize((Blk*)b)); if(b->pv) b->pv->nx=b->nx; else g_bins[i]=b->nx; if(b->nx) b->nx->pv=b->pv; }
static void rt_init(){
    if(!g_arena){
        static const unsigned mbs[]={16,12,8,6,4,2};
        unsigned cap=page_allocator_free_count()/(3*256); /* never take more than a third of free RAM */
        for(unsigned m: mbs){ if(m>cap) continue; uint64_t a=page_alloc_contig(m<<8,0x03100000ULL); if(a){ g_arena=(uint8_t*)a; g_arena_sz=(size_t)m<<20; break; } }
        if(!g_arena) return;
    }
    g_rt_init=true; g_used_bytes=0; for(int i=0;i<NBINS;i++) g_bins[i]=0;
    /* [first free block] [end sentinel(used, size 0)] */
    uint8_t* base=g_arena; g_end=g_arena+g_arena_sz-32;
    FBlk* f=(FBlk*)base; f->prev=0; f->size=(size_t)(g_end-base); bin_add(f);
    Blk* s=(Blk*)g_end; s->prev=f->size; s->size=1;
}
static inline Blk* nextb(Blk* b){ return (Blk*)((uint8_t*)b+bsize(b)); }
extern "C" void* malloc(size_t n){
    if(g_ctor_phase){
        size_t need=(n+16+15)&~(size_t)15; if(need<32) need=32;
        if(g_boot_used+need>sizeof g_boot) lh_panic("boot heap full");
        Blk* b=(Blk*)(g_boot+g_boot_used); g_boot_used+=need; b->prev=0; b->size=need|1; return (uint8_t*)b+16;
    }
    if(!g_rt_init) rt_init();
    if(!g_rt_init) return 0;
    if(n==0) n=1;
    size_t need=(n+16+15)&~(size_t)15; if(need<32) need=32;
    for(int i=bin_of(need);i<NBINS;i++){
        for(FBlk* f=g_bins[i];f;f=f->nx){
            if(bsize((Blk*)f)<need) continue;
            bin_del(f); size_t sz=bsize((Blk*)f);
            if(sz-need>=48){
                FBlk* r=(FBlk*)((uint8_t*)f+need); r->prev=need; r->size=sz-need; nextb((Blk*)r)->prev=r->size; bin_add(r);
                f->size=need|1;
            } else f->size=sz|1;
            g_used_bytes+=bsize((Blk*)f);
            return (uint8_t*)f+16;
        }
    }
    return 0;
}
extern "C" void free(void* p){
    if(!p||in_boot(p)) return; Blk* b=(Blk*)((uint8_t*)p-16); if(!bused(b)) lh_panic("double free");
    size_t sz=bsize(b); g_used_bytes-=sz; b->size=sz;
    Blk* nx=nextb(b);
    if(!bused(nx)){ bin_del((FBlk*)nx); sz+=bsize(nx); b->size=sz; }
    if(b->prev){ Blk* pv=(Blk*)((uint8_t*)b-b->prev); if(!bused(pv)){ bin_del((FBlk*)pv); sz+=bsize(pv); pv->size=sz; b=pv; } }
    Blk* after=nextb(b); after->prev=sz; b->size=sz; bin_add((FBlk*)b);
}
extern "C" void* memcpy(void*,const void*,size_t);
extern "C" void* memset(void*,int,size_t);
extern "C" void* calloc(size_t a,size_t b){ size_t n=a*b; void* p=malloc(n); if(p) memset(p,0,n); return p; }
extern "C" void* realloc(void* p,size_t n){
    if(!p) return malloc(n); if(n==0){ free(p); return 0; }
    Blk* b=(Blk*)((uint8_t*)p-16); size_t have=bsize(b)-16; if(n<=have) return p;
    void* q=malloc(n); if(!q) return 0; memcpy(q,p,have); free(p); return q;
}
extern "C" unsigned long rt_heap_used(){ return g_used_bytes; }
extern "C" void rt_oom(void);
void* operator new(size_t n){ void* p=malloc(n); if(!p) rt_oom(); return p; }
void* operator new[](size_t n){ return operator new(n); }
void* operator new(size_t n,const std::nothrow_t&) noexcept { return malloc(n); }
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p,size_t) noexcept { free(p); }
void operator delete[](void* p) noexcept { free(p); }
void operator delete[](void* p,size_t) noexcept { free(p); }

/* ------------------------------------------------------------------ string.h */
extern "C" {
size_t strlen(const char* s){ size_t n=0; while(s[n]) n++; return n; }
int strcmp(const char* a,const char* b){ while(*a&&*a==*b){a++;b++;} return (unsigned char)*a-(unsigned char)*b; }
int strncmp(const char* a,const char* b,size_t n){ for(;n;n--,a++,b++){ if(*a!=*b) return (unsigned char)*a-(unsigned char)*b; if(!*a) return 0; } return 0; }
static int lc(int c){ return (c>='A'&&c<='Z')?c+32:c; }
int strcasecmp(const char* a,const char* b){ while(*a&&lc((unsigned char)*a)==lc((unsigned char)*b)){a++;b++;} return lc((unsigned char)*a)-lc((unsigned char)*b); }
int strncasecmp(const char* a,const char* b,size_t n){ for(;n;n--,a++,b++){ int x=lc((unsigned char)*a),y=lc((unsigned char)*b); if(x!=y) return x-y; if(!x) return 0; } return 0; }
char* strcpy(char* d,const char* s){ char* r=d; while((*d++=*s++)); return r; }
char* strchr(const char* s,int c){ for(;;s++){ if(*s==(char)c) return (char*)s; if(!*s) return 0; } }
int memcmp(const void* a,const void* b,size_t n){ const uint8_t* x=(const uint8_t*)a; const uint8_t* y=(const uint8_t*)b; for(size_t i=0;i<n;i++) if(x[i]!=y[i]) return x[i]-y[i]; return 0; }
void* memchr(const void* s,int c,size_t n){ const uint8_t* p=(const uint8_t*)s; for(size_t i=0;i<n;i++) if(p[i]==(uint8_t)c) return (void*)(p+i); return 0; }
char* strdup(const char* s){ size_t n=strlen(s)+1; char* p=(char*)malloc(n); if(p) memcpy(p,s,n); return p; }
char* strstr(const char* h,const char* n){ size_t l=strlen(n); if(!l) return (char*)h; for(;*h;h++) if(*h==*n&&strncmp(h,n,l)==0) return (char*)h; return 0; }
void* memmove_rt(void* d,const void* s,size_t n);
void abort(){ lh_panic("abort() called"); for(;;){} }
void __assert_fail(const char* a,const char* f,unsigned l,const char* fn){ (void)f;(void)l;(void)fn; lh_serial("assert failed: "); lh_serial(a); lh_panic("assertion failed"); for(;;){} }
void __cxa_pure_virtual(){ lh_panic("pure virtual call"); }
int __cxa_atexit(void(*)(void*),void*,void*){ return 0; }
void* __dso_handle=0;
char __libc_single_threaded=1;
int pthread_mutex_lock(void*){ return 0; }
int pthread_mutex_unlock(void*){ return 0; }
static int g_errno; int* __errno_location(){ return &g_errno; }

/* ctype */
static unsigned short g_ct[384]; static int g_ctl[384]; static int g_ctu[384]; static bool g_ct_init=false;
static void ct_init(){
    g_ct_init=true;
    for(int i=-128;i<256;i++){
        unsigned short f=0; int c=i&255; if(i<0) c=-1;
        if(i>=0){
            bool up=c>='A'&&c<='Z', lo=c>='a'&&c<='z', dg=c>='0'&&c<='9', sp=(c>=9&&c<=13)||c==32;
            if(up) f|=0x100; if(lo) f|=0x200; if(up||lo) f|=0x400; if(dg) f|=0x800;
            if(dg||(c>='a'&&c<='f')||(c>='A'&&c<='F')) f|=0x1000;
            if(sp) f|=0x2000; if(c>=32&&c<127) f|=0x4000; if(c>32&&c<127) f|=0x8000;
            if(c==' '||c==9) f|=0x1; if(c<32||c==127) f|=0x2;
            if(c>32&&c<127&&!(up||lo||dg)) f|=0x4; if(up||lo||dg) f|=0x8;
        }
        g_ct[i+128]=f; g_ctl[i+128]=(i>='A'&&i<='Z')?i+32:i; g_ctu[i+128]=(i>='a'&&i<='z')?i-32:i;
    }
}
const unsigned short** __ctype_b_loc(){ if(!g_ct_init) ct_init(); static const unsigned short* p; p=g_ct+128; return &p; }
const int** __ctype_tolower_loc(){ if(!g_ct_init) ct_init(); static const int* p; p=g_ctl+128; return &p; }
const int** __ctype_toupper_loc(){ if(!g_ct_init) ct_init(); static const int* p; p=g_ctu+128; return &p; }
int isalnum(int c){ return (c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z'); }
int isspace(int c){ return c==' '||(c>=9&&c<=13); }
int tolower(int c){ return lc(c); }
int toupper(int c){ return (c>='a'&&c<='z')?c-32:c; }

long strtol(const char* s,char** e,int base){
    while(isspace((unsigned char)*s)) s++; int neg=0; if(*s=='-'){neg=1;s++;} else if(*s=='+') s++;
    if((base==0||base==16)&&s[0]=='0'&&(s[1]=='x'||s[1]=='X')){ s+=2; base=16; } else if(base==0) base=(s[0]=='0')?8:10;
    long v=0; for(;;s++){ int d; char c=*s; if(c>='0'&&c<='9') d=c-'0'; else if(c>='a'&&c<='z') d=c-'a'+10; else if(c>='A'&&c<='Z') d=c-'A'+10; else break; if(d>=base) break; v=v*base+d; }
    if(e) *e=(char*)s; return neg?-v:v;
}
long __isoc23_strtol(const char* s,char** e,int b){ return strtol(s,e,b); }
double strtod(const char* s,char** e){
    while(isspace((unsigned char)*s)) s++; int neg=0; if(*s=='-'){neg=1;s++;} else if(*s=='+') s++;
    double v=0; while(*s>='0'&&*s<='9'){ v=v*10+(*s-'0'); s++; }
    if(*s=='.'){ s++; double f=0.1; while(*s>='0'&&*s<='9'){ v+=(*s-'0')*f; f*=0.1; s++; } }
    if(*s=='e'||*s=='E'){ const char* t=s+1; int en=0,eneg=0; if(*t=='-'){eneg=1;t++;} else if(*t=='+') t++; if(*t>='0'&&*t<='9'){ while(*t>='0'&&*t<='9'){ en=en*10+(*t-'0'); t++; } double m=1; for(int i=0;i<en&&i<308;i++) m*=10; v=eneg?v/m:v*m; s=t; } }
    if(e) *e=(char*)s; return neg?-v:v;
}
}

/* ------------------------------------------------------------------ math */
extern "C" {
double floor(double x){ if(x!=x||x>4503599627370496.0||x<-4503599627370496.0) return x; double t=(double)(long long)x; return (t>x)?t-1:t; }
double ceil(double x){ double f=floor(x); return f<x?f+1:f; }
float floorf(float x){ return (float)floor(x); }
double fabs(double x){ return x<0?-x:x; }
double sqrt(double x){ double r; __asm__("sqrtsd %1,%0":"=x"(r):"x"(x)); return r; }
float sqrtf(float x){ float r; __asm__("sqrtss %1,%0":"=x"(r):"x"(x)); return r; }
double fmod(double a,double b){ if(b==0) return 0.0/0.0; double q=a/b; double t=(double)(long long)q; return a-t*b; }
float fmodf(float a,float b){ return (float)fmod(a,b); }
double round(double x){ return x<0?-floor(-x+0.5):floor(x+0.5); }
float roundf(float x){ return (float)round(x); }
long lround(double x){ return (long)round(x); }
double nearbyint(double x){ double f=floor(x); double d=x-f; if(d<0.5) return f; if(d>0.5) return f+1; return (((long long)f)&1)?f+1:f; }
static double ln_(double x){            /* natural log, x>0 */
    int e=0; while(x>1.5){ x*=0.5; e++; } while(x<0.75){ x*=2; e--; }
    double y=(x-1)/(x+1), y2=y*y, s=0, t=y; for(int i=1;i<40;i+=2){ s+=t/i; t*=y2; }
    return 2*s+e*0.6931471805599453;
}
static double exp_(double x){
    if(x>709) return 1e308*10; if(x<-745) return 0;
    int k=(int)floor(x/0.6931471805599453+0.5); double r=x-k*0.6931471805599453;
    double s=1,t=1; for(int i=1;i<30;i++){ t*=r/i; s+=t; }
    while(k>0){ s*=2; k--; } while(k<0){ s*=0.5; k++; } return s;
}
double pow(double x,double y){
    if(y==0) return 1; if(x==0) return y>0?0:1e308*10;
    if(y==floor(y)&&fabs(y)<64){ double r=1,b=x; long long n=(long long)fabs(y); while(n){ if(n&1) r*=b; b*=b; n>>=1; } return y<0?1/r:r; }
    if(x<0) return 0.0/0.0; return exp_(y*ln_(x));
}
static double sin_(double x){ const double PI=3.14159265358979323846; x=fmod(x,2*PI); if(x>PI) x-=2*PI; if(x<-PI) x+=2*PI;
    double t=x,s=x,x2=x*x; for(int i=1;i<14;i++){ t*=-x2/((2*i)*(2*i+1)); s+=t; } return s; }
double sin(double x){ return sin_(x); }
double cos(double x){ return sin_(x+1.5707963267948966); }
double tan(double x){ double c=cos(x); return c==0?1e308:sin(x)/c; }
static double atan_(double x){ /* |x|<=1 series after reduction */
    bool neg=x<0; if(neg) x=-x; bool inv=x>1; if(inv) x=1/x;
    double r=x; if(x>0.4142){ r=(x-1)/(x+1); }
    double s=r,t=r,r2=r*r; for(int i=1;i<30;i++){ t*=-r2; s+=t/(2*i+1); }
    if(x>0.4142) s+=0.7853981633974483;
    if(inv) s=1.5707963267948966-s; return neg?-s:s;
}
double atan(double x){ return atan_(x); }
double atan2(double y,double x){ const double PI=3.14159265358979323846;
    if(x>0) return atan_(y/x); if(x<0) return y>=0?atan_(y/x)+PI:atan_(y/x)-PI;
    return y>0?PI/2:(y<0?-PI/2:0); }
double exp(double x){ return exp_(x); }
double log(double x){ return x>0?ln_(x):-1e308*10; }
}

/* ------------------------------------------------------------------ printf */
extern "C" {
static void putn(char* buf,size_t cap,size_t& n,char c){ if(n+1<cap) buf[n]=c; n++; }
static void puts_(char* buf,size_t cap,size_t& n,const char* s,int len){ for(int i=0;i<len;i++) putn(buf,cap,n,s[i]); }
static int fmt_u(char* o,unsigned long long v,int base,bool up){ char t[24]; int n=0; if(!v) t[n++]='0'; while(v){ int d=(int)(v%base); t[n++]=(char)(d<10?'0'+d:(up?'A':'a')+d-10); v/=base; } for(int i=0;i<n;i++) o[i]=t[n-1-i]; return n; }
static int fmt_f(char* o,double v,int prec){ /* fixed */
    char t[400]; int n=0; if(v<0){ o[n++]='-'; v=-v; }
    if(v>1e17){ o[n++]='i'; o[n++]='n'; o[n++]='f'; return n; }
    double ip=floor(v); double fp=v-ip; unsigned long long iv=(unsigned long long)ip;
    double scale=1; for(int i=0;i<prec;i++) scale*=10; unsigned long long fv=(unsigned long long)(fp*scale+0.5); if(fv>=(unsigned long long)scale){ iv++; fv=0; }
    n+=fmt_u(o+n,iv,10,false);
    if(prec>0){ o[n++]='.'; char f[24]; int fl=fmt_u(f,fv,10,false); for(int i=fl;i<prec;i++) o[n++]='0'; for(int i=0;i<fl;i++) o[n++]=f[i]; }
    (void)t; return n;
}
int vsnprintf(char* buf,size_t cap,const char* fmt,va_list ap){
    size_t n=0;
    for(;*fmt;fmt++){
        if(*fmt!='%'){ putn(buf,cap,n,*fmt); continue; }
        fmt++; bool left=false,zero=false,plus=false; 
        for(;;fmt++){ if(*fmt=='-') left=true; else if(*fmt=='0') zero=true; else if(*fmt=='+') plus=true; else if(*fmt==' '||*fmt=='#'){} else break; }
        int width=0; if(*fmt=='*'){ width=va_arg(ap,int); fmt++; } else while(*fmt>='0'&&*fmt<='9') width=width*10+(*fmt++-'0');
        int prec=-1; if(*fmt=='.'){ fmt++; prec=0; if(*fmt=='*'){ prec=va_arg(ap,int); fmt++; } else while(*fmt>='0'&&*fmt<='9') prec=prec*10+(*fmt++-'0'); }
        int lng=0; while(*fmt=='l'||*fmt=='z'||*fmt=='h'||*fmt=='j'||*fmt=='t'){ if(*fmt=='l'||*fmt=='z'||*fmt=='j'||*fmt=='t') lng++; fmt++; }
        char tmp[420]; int tl=0; const char* sp=tmp;
        switch(*fmt){
            case 'd': case 'i': { long long v=lng?va_arg(ap,long long):va_arg(ap,int); bool neg=v<0; unsigned long long u=neg?-(unsigned long long)v:(unsigned long long)v; if(neg) tmp[tl++]='-'; else if(plus) tmp[tl++]='+'; tl+=fmt_u(tmp+tl,u,10,false); break; }
            case 'u': { unsigned long long v=lng?va_arg(ap,unsigned long long):va_arg(ap,unsigned); tl=fmt_u(tmp,v,10,false); break; }
            case 'x': case 'X': { unsigned long long v=lng?va_arg(ap,unsigned long long):va_arg(ap,unsigned); tl=fmt_u(tmp,v,16,*fmt=='X'); break; }
            case 'p': { unsigned long long v=(unsigned long long)va_arg(ap,void*); tmp[tl++]='0'; tmp[tl++]='x'; tl+=fmt_u(tmp+tl,v,16,false); break; }
            case 'c': tmp[tl++]=(char)va_arg(ap,int); break;
            case 's': { sp=va_arg(ap,const char*); if(!sp) sp="(null)"; tl=0; while(sp[tl]&&(prec<0||tl<prec)) tl++; break; }
            case 'f': case 'F': { double v=va_arg(ap,double); tl=fmt_f(tmp,v,prec<0?6:prec); break; }
            case 'g': case 'G': case 'e': case 'E': { double v=va_arg(ap,double); int p=prec<0?6:(prec==0?1:prec);
                if(v==0){ tmp[tl++]='0'; break; }
                if(v<0){ tmp[tl++]='-'; v=-v; }
                int e10=0; double m=v; while(m>=10){ m/=10; e10++; } while(m<1){ m*=10; e10--; }
                if(e10<-5||e10>=p){ char f[420]; int fl=fmt_f(f,m,p-1<17?p-1:17); if(*fmt=='g'||*fmt=='G'){ while(fl>0&&f[fl-1]=='0') fl--; if(fl>0&&f[fl-1]=='.') fl--; } for(int i=0;i<fl;i++) tmp[tl++]=f[i]; tmp[tl++]='e'; tmp[tl++]=e10<0?'-':'+'; int ae=e10<0?-e10:e10; if(ae<10) tmp[tl++]='0'; tl+=fmt_u(tmp+tl,ae,10,false); }
                else { int dp=p-1-e10; if(dp<0) dp=0; if(dp>17) dp=17; char f[420]; int fl=fmt_f(f,v,dp); if(*fmt=='g'||*fmt=='G'){ bool dot=false; for(int i=0;i<fl;i++) if(f[i]=='.') dot=true; if(dot){ while(fl>0&&f[fl-1]=='0') fl--; if(fl>0&&f[fl-1]=='.') fl--; } } if(tmp[0]=='-') tl=0; if(v!=0&&tl==0&&false){} 
                    /* re-emit sign */ if(v<0) {} for(int i=0;i<fl;i++) tmp[tl++]=f[i]; if(tmp[0]!='-'&&false){} }
                break; }
            case '%': tmp[tl++]='%'; break;
            case 0: fmt--; break;
            default: tmp[tl++]='%'; tmp[tl++]=*fmt; break;
        }
        int pad=width>tl?width-tl:0;
        if(!left&&!zero) for(int i=0;i<pad;i++) putn(buf,cap,n,' ');
        if(!left&&zero){ int k=0; if(tl&&(sp[0]=='-'||sp[0]=='+')){ putn(buf,cap,n,sp[0]); k=1; } for(int i=0;i<pad;i++) putn(buf,cap,n,'0'); puts_(buf,cap,n,sp+k,tl-k); }
        else { puts_(buf,cap,n,sp,tl); if(left) for(int i=0;i<pad;i++) putn(buf,cap,n,' '); }
    }
    if(cap) buf[n<cap?n:cap-1]=0; return (int)n;
}
int snprintf(char* b,size_t c,const char* f,...){ va_list ap; va_start(ap,f); int r=vsnprintf(b,c,f,ap); va_end(ap); return r; }
int sprintf(char* b,const char* f,...){ va_list ap; va_start(ap,f); int r=vsnprintf(b,1<<20,f,ap); va_end(ap); return r; }
int __snprintf_chk(char* b,size_t c,int,size_t,const char* f,...){ va_list ap; va_start(ap,f); int r=vsnprintf(b,c,f,ap); va_end(ap); return r; }
int __vsnprintf_chk(char* b,size_t c,int,size_t,const char* f,va_list ap){ return vsnprintf(b,c,f,ap); }
int __printf_chk(int,const char* f,...){ char t[512]; va_list ap; va_start(ap,f); int r=vsnprintf(t,sizeof t,f,ap); va_end(ap); lh_serial(t); return r; }
int printf(const char* f,...){ char t[512]; va_list ap; va_start(ap,f); int r=vsnprintf(t,sizeof t,f,ap); va_end(ap); lh_serial(t); return r; }
}

/* ------------------------------------------------------------------ libstdc++ glue */
#include <new>
namespace std {
    const nothrow_t nothrow{};
    void __throw_bad_alloc(){ lh_panic("bad_alloc"); for(;;){} }
    void __throw_bad_array_new_length(){ lh_panic("bad_array_new_length"); for(;;){} }
    void __throw_bad_function_call(){ lh_panic("bad_function_call"); for(;;){} }
    void __throw_length_error(const char* s){ lh_serial(s); lh_panic("length_error"); for(;;){} }
    void __throw_logic_error(const char* s){ lh_serial(s); lh_panic("logic_error"); for(;;){} }
    void __throw_out_of_range(const char* s){ lh_serial(s); lh_panic("out_of_range"); for(;;){} }
    void __throw_out_of_range_fmt(const char* s,...){ lh_serial(s); lh_panic("out_of_range"); for(;;){} }
    void __throw_system_error(int){ lh_panic("system_error"); for(;;){} }
    void __throw_invalid_argument(const char* s){ lh_serial(s); lh_panic("invalid_argument"); for(;;){} }
    void __throw_bad_variant_access(const char*){ lh_panic("bad_variant_access"); for(;;){} }
    struct _Sp_make_shared_tag { static bool _S_eq(const void*) noexcept; };
}

/* Engine memory management helpers (see lh_engine.cpp). */
extern "C" int rt_arena_ready(void){ if(!g_rt_init) rt_init(); return g_rt_init; }
extern "C" void rt_arena_reset(void){ g_rt_init=false; if(g_arena) rt_init(); }
extern "C" void** rt_oom_buf(void){ return g_oom_jmp; }
extern "C" void rt_oom_arm(int on){ g_oom_armed=on; }
extern "C" void rt_oom(void){ if(g_oom_armed){ g_oom_armed=false; __builtin_longjmp(g_oom_jmp,1); } lh_panic("out of memory"); }
extern "C" void rt_arena_release(void){
    if(!g_arena) return;
    for(size_t o=0;o<g_arena_sz;o+=4096) page_free_frame((uint64_t)(uintptr_t)g_arena+o);
    g_arena=0; g_arena_sz=0; g_rt_init=false; for(int i=0;i<NBINS;i++) g_bins[i]=0;
}
