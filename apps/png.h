/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_PNG_H
#define LIGHTOS_PNG_H

/* Small freestanding PNG reader for the built-in viewer.
 * Supported: non-interlaced 8-bit grayscale, grayscale+alpha, RGB, RGBA and
 * indexed images. IDAT uses a local DEFLATE decoder; no libc/zlib required. */
#include <stdint.h>

static const uint32_t PNG_MAX_W = 800;
static const uint32_t PNG_MAX_H = 600;
static const uint32_t PNG_MAX_FILE = 49152;
static const uint32_t PNG_RAW_CAP = PNG_MAX_W*PNG_MAX_H*4 + PNG_MAX_H;

struct PngHuffman {
    uint16_t count[16], first_code[16], first_symbol[16], symbols[288];
    uint8_t max_bits;
};
struct PngBits {
    const uint8_t* data; uint32_t size, pos, bits; uint32_t value;
};

static uint8_t png_raw[PNG_RAW_CAP];
static uint8_t png_idat[PNG_MAX_FILE];
static uint32_t png_pixels[PNG_MAX_W*PNG_MAX_H];

static uint32_t png_be32(const uint8_t* p){
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static uint32_t png_crc32(const uint8_t* p,uint32_t n){
    uint32_t c=0xFFFFFFFFu;
    for(uint32_t i=0;i<n;i++){
        c^=p[i];
        for(int b=0;b<8;b++) c=(c>>1)^((c&1)?0xEDB88320u:0);
    }
    return c^0xFFFFFFFFu;
}
static bool png_bits_read(PngBits& b,int n,uint32_t& out){
    while(b.bits<(uint32_t)n){ if(b.pos>=b.size)return false; b.value|=(uint32_t)b.data[b.pos++]<<b.bits; b.bits+=8; }
    out=b.value&((1u<<n)-1u); b.value>>=n; b.bits-=n; return true;
}
static void png_bits_align(PngBits& b){ uint32_t drop=b.bits&7u; b.value>>=drop; b.bits-=drop; }
static bool png_huff_build(PngHuffman& h,const uint8_t* lens,int n){
    for(int i=0;i<16;i++) h.count[i]=h.first_code[i]=h.first_symbol[i]=0;
    h.max_bits=0;
    for(int i=0;i<n;i++){
        if(lens[i]>15)return false;
        if(lens[i]){h.count[lens[i]]++;if(lens[i]>h.max_bits)h.max_bits=lens[i];}
    }
    if(!h.max_bits)return false;
    uint32_t code=0,offset=0;
    for(int bits=1;bits<=15;bits++){
        code=(code+h.count[bits-1])<<1;
        if(code+h.count[bits]>(1u<<bits))return false;
        h.first_code[bits]=(uint16_t)code;
        h.first_symbol[bits]=(uint16_t)offset;
        offset+=h.count[bits];
    }
    uint16_t next[16];
    for(int i=0;i<16;i++)next[i]=h.first_symbol[i];
    for(int s=0;s<n;s++)if(lens[s])h.symbols[next[lens[s]]++]=(uint16_t)s;
    return true;
}
static bool png_huff_symbol(PngBits& b,const PngHuffman& h,uint32_t& sym){
    uint32_t code=0;
    for(uint32_t len=1;len<=h.max_bits;len++){
        uint32_t bit;if(!png_bits_read(b,1,bit))return false;
        code=(code<<1)|bit;
        uint32_t first=h.first_code[len],count=h.count[len];
        if(code>=first&&code-first<count){sym=h.symbols[h.first_symbol[len]+code-first];return true;}
    }
    return false;
}

static bool png_inflate(const uint8_t* z,uint32_t zlen,uint8_t* out,uint32_t cap,uint32_t expected){
    if(zlen<6 || (z[0]&15)!=8 || (((uint32_t)z[0]<<8)|z[1])%31 || (z[1]&32))return false;
    PngBits b={z+2,zlen-6,0,0,0}; uint32_t op=0; bool final=false;
    static const uint16_t lbase[29]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t lextra[29]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t dbase[30]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t dextra[30]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    while(!final){
        uint32_t f,t;if(!png_bits_read(b,1,f)||!png_bits_read(b,2,t))return false; final=f!=0;
        if(t==0){
            png_bits_align(b); uint32_t lo,hi;if(!png_bits_read(b,16,lo)||!png_bits_read(b,16,hi)||((lo^0xFFFFu)&0xFFFFu)!=hi)return false;
            if(lo>cap-op)return false;
            for(uint32_t i=0;i<lo;i++){uint32_t v;if(!png_bits_read(b,8,v))return false;out[op++]=(uint8_t)v;}
            continue;
        }
        if(t==3)return false;
        uint8_t ll[288],dl[32]; int nl,nd; PngHuffman lh,dh;
        if(t==1){
            nl=288;nd=32;
            for(int i=0;i<=143;i++)ll[i]=8;for(int i=144;i<=255;i++)ll[i]=9;
            for(int i=256;i<=279;i++)ll[i]=7;for(int i=280;i<288;i++)ll[i]=8;
            for(int i=0;i<32;i++)dl[i]=5;
        } else {
            uint32_t a,c,e;if(!png_bits_read(b,5,a)||!png_bits_read(b,5,c)||!png_bits_read(b,4,e))return false;
            nl=(int)a+257;nd=(int)c+1;int nc=(int)e+4;
            uint8_t cl[19]={0};static const uint8_t order[19]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            for(int i=0;i<nc;i++){uint32_t v;if(!png_bits_read(b,3,v))return false;cl[order[i]]=(uint8_t)v;}
            PngHuffman ch;if(!png_huff_build(ch,cl,19))return false;
            uint8_t all[320];int total=nl+nd,pos=0;
            while(pos<total){
                uint32_t s;if(!png_huff_symbol(b,ch,s))return false;
                if(s<=15)all[pos++]=(uint8_t)s;
                else if(s==16){
                    if(!pos)return false;uint32_t r;if(!png_bits_read(b,2,r))return false;uint32_t n=r+3;uint8_t v=all[pos-1];if(n>(uint32_t)(total-pos))return false;while(n--)all[pos++]=v;
                } else if(s==17||s==18){
                    uint32_t r;if(!png_bits_read(b,s==17?3:7,r))return false;uint32_t n=r+(s==17?3:11);if(n>(uint32_t)(total-pos))return false;while(n--)all[pos++]=0;
                } else return false;
            }
            for(int i=0;i<nl;i++)ll[i]=all[i];for(int i=0;i<nd;i++)dl[i]=all[nl+i];
        }
        if(!png_huff_build(lh,ll,nl)||!png_huff_build(dh,dl,nd))return false;
        for(;;){
            uint32_t s;if(!png_huff_symbol(b,lh,s))return false;
            if(s<256){if(op>=cap)return false;out[op++]=(uint8_t)s;continue;}
            if(s==256)break;
            if(s<257||s>285)return false;
            int li=(int)s-257;uint32_t ex=0;if(lextra[li]&&!png_bits_read(b,lextra[li],ex))return false;
            uint32_t length=lbase[li]+ex,ds;if(!png_huff_symbol(b,dh,ds)||ds>=30)return false;
            ex=0;if(dextra[ds]&&!png_bits_read(b,dextra[ds],ex))return false;
            uint32_t dist=dbase[ds]+ex;if(!dist||dist>op||length>cap-op)return false;
            while(length--){out[op]=out[op-dist];op++;}
        }
    }
    if(op!=expected)return false;
    uint32_t a=1,bb=0;for(uint32_t i=0;i<op;i++){a=(a+out[i])%65521;bb=(bb+a)%65521;}
    return ((bb<<16)|a)==png_be32(z+zlen-4);
}

static int png_paeth(int a,int b,int c){int p=a+b-c,pa=p-a;if(pa<0)pa=-pa;int pb=p-b;if(pb<0)pb=-pb;int pc=p-c;if(pc<0)pc=-pc;return pa<=pb&&pa<=pc?a:(pb<=pc?b:c);}

static bool png_decode(const uint8_t* file,uint32_t size,uint32_t& width,uint32_t& height,uint32_t*& pixels){
    static const uint8_t sig[8]={137,80,78,71,13,10,26,10};
    if(!file||size<8||size>PNG_MAX_FILE)return false;for(int i=0;i<8;i++)if(file[i]!=sig[i])return false;
    uint32_t w=0,h=0,idat_len=0;uint8_t depth=0,ct=0,interlace=0;bool ihdr=false,iend=false,seen_idat=false;
    uint8_t palette[768]={0},alpha[256];for(int i=0;i<256;i++)alpha[i]=255;uint32_t palette_n=0;
    uint16_t tr_gray=0,tr_r=0,tr_g=0,tr_b=0;bool has_gray=false,has_rgb=false;uint32_t pos=8;
    while(pos+12<=size){
        uint32_t len=png_be32(file+pos);if(len>size-pos-12)return false;
        const uint8_t* type=file+pos+4;const uint8_t* data=file+pos+8;
        if(png_crc32(type,len+4)!=png_be32(data+len))return false;
        if(type[0]=='I'&&type[1]=='H'&&type[2]=='D'&&type[3]=='R'){
            if(ihdr||len!=13)return false;w=png_be32(data);h=png_be32(data+4);depth=data[8];ct=data[9];
            if(!w||!h||w>PNG_MAX_W||h>PNG_MAX_H||depth!=8||data[10]!=0||data[11]!=0)return false;
            interlace=data[12];if(interlace!=0)return false;ihdr=true;
        } else if(type[0]=='P'&&type[1]=='L'&&type[2]=='T'&&type[3]=='E'){
            if(!len||len>768||len%3)return false;palette_n=len/3;for(uint32_t i=0;i<len;i++)palette[i]=data[i];
        } else if(type[0]=='t'&&type[1]=='R'&&type[2]=='N'&&type[3]=='S'){
            if(ct==3){if(len>256)return false;for(uint32_t i=0;i<len;i++)alpha[i]=data[i];}
            else if(ct==0&&len==2){tr_gray=(uint16_t)((data[0]<<8)|data[1]);has_gray=true;}
            else if(ct==2&&len==6){tr_r=(uint16_t)((data[0]<<8)|data[1]);tr_g=(uint16_t)((data[2]<<8)|data[3]);tr_b=(uint16_t)((data[4]<<8)|data[5]);has_rgb=true;}
        } else if(type[0]=='I'&&type[1]=='D'&&type[2]=='A'&&type[3]=='T'){
            if(!ihdr||len>PNG_MAX_FILE-idat_len)return false;seen_idat=true;for(uint32_t i=0;i<len;i++)png_idat[idat_len++]=data[i];
        } else if(type[0]=='I'&&type[1]=='E'&&type[2]=='N'&&type[3]=='D'){
            if(len!=0)return false;iend=true;pos+=12;break;
        } else {
            /* Unknown critical chunks affect decoding; unknown ancillary
             * chunks can safely be skipped. PNG marks ancillary by bit 5. */
            if((type[0]&0x20)==0)return false;
        }
        pos+=len+12;
    }
    if(!ihdr||!iend||!seen_idat||!idat_len)return false;
    int channels=ct==0?1:ct==2?3:ct==3?1:ct==4?2:ct==6?4:0;if(!channels||(ct==3&&!palette_n))return false;
    uint32_t row=(uint32_t)channels*w, stride=row+1, raw_size=stride*h;if(raw_size>PNG_RAW_CAP)return false;
    if(!png_inflate(png_idat,idat_len,png_raw,PNG_RAW_CAP,raw_size))return false;
    for(uint32_t y=0;y<h;y++){
        uint8_t* scan=png_raw+y*stride+1;uint8_t filter=png_raw[y*stride];if(filter>4)return false;
        const uint8_t* prev=y?png_raw+(y-1)*stride+1:0;
        for(uint32_t x=0;x<row;x++){
            int left=x>=(uint32_t)channels?scan[x-channels]:0,up=prev?prev[x]:0,ul=(prev&&x>=(uint32_t)channels)?prev[x-channels]:0;
            int add=filter==1?left:filter==2?up:filter==3?(left+up)/2:filter==4?png_paeth(left,up,ul):0;
            scan[x]=(uint8_t)(scan[x]+add);
        }
    }
    for(uint32_t y=0;y<h;y++){
        const uint8_t* scan=png_raw+y*stride+1;
        for(uint32_t x=0;x<w;x++){
            const uint8_t* q=scan+x*channels;uint8_t r=0,g=0,b=0,a=255;
            if(ct==0){r=g=b=q[0];if(has_gray&&q[0]==(uint8_t)tr_gray)a=0;}
            else if(ct==2){r=q[0];g=q[1];b=q[2];if(has_rgb&&r==(uint8_t)tr_r&&g==(uint8_t)tr_g&&b==(uint8_t)tr_b)a=0;}
            else if(ct==3){uint8_t ix=q[0];if(ix>=palette_n)return false;r=palette[ix*3];g=palette[ix*3+1];b=palette[ix*3+2];a=alpha[ix];}
            else if(ct==4){r=g=b=q[0];a=q[1];}
            else {r=q[0];g=q[1];b=q[2];a=q[3];}
            /* ÖNEMLİ: artık r/g/b HAM (beyaza karıştırılmamış) ve gerçek alfa
             * en üst bayta paketleniyor (0xAARRGGBB). ÖNCEDEN burada şeffaflık
             * her zaman BEYAZA karıştırılıyordu ve alfa tamamen atılıyordu —
             * bu, şeffaf kenarlı ikonların kenarında beyaz bir "hale"
             * görünmesine sebep oluyordu (masaüstü ikonlarında fark edildi).
             * Artık her ÇAĞIRAN (imageviewer, SysInfo logosu, masaüstü
             * ikonları) kendi arka planına göre doğru alfa harmanlaması
             * yapıyor — bkz. her birindeki ilgili yorum. */
            png_pixels[y*w+x]=((uint32_t)a<<24)|((uint32_t)r<<16)|((uint32_t)g<<8)|b;
        }
    }
    width=w;height=h;pixels=png_pixels;return true;
}

#endif
