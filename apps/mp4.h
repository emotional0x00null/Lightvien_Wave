/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_MP4_H
#define LIGHTOS_MP4_H

/* ISO Base Media File Format reader for MP4 metadata. This parses box
 * boundaries, movie duration, handlers, dimensions and sample-entry codecs;
 * compressed sample decoding/playback is a separate media-engine layer. */
#include <stdint.h>

struct Mp4Box { uint32_t start,data,end; uint8_t type[4]; };
struct Mp4TrackInfo {
    char handler[5],codec[5];
    uint32_t width,height;
    uint64_t duration_ms;
};
struct Mp4Info {
    uint32_t track_count;
    uint64_t duration_ms;
    Mp4TrackInfo tracks[4];
};

static uint32_t mp4_be32(const uint8_t* p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static uint64_t mp4_be64(const uint8_t* p){return ((uint64_t)mp4_be32(p)<<32)|mp4_be32(p+4);}
static bool mp4_type(const Mp4Box& b,const char* s){return b.type[0]==s[0]&&b.type[1]==s[1]&&b.type[2]==s[2]&&b.type[3]==s[3];}
static bool mp4_next_box(const uint8_t* data,uint32_t end,uint32_t& pos,Mp4Box& out){
    if(pos>end||end-pos<8)return false;
    uint32_t size=mp4_be32(data+pos),header=8;
    for(int i=0;i<4;i++)out.type[i]=data[pos+4+i];
    if(size==1){if(end-pos<16)return false;uint64_t large=mp4_be64(data+pos+8);if(large>0xFFFFFFFFu)return false;size=(uint32_t)large;header=16;}
    else if(size==0)size=end-pos;
    if(size<header||size>end-pos)return false;
    out.start=pos;out.data=pos+header;out.end=pos+size;pos=out.end;return true;
}
static bool mp4_find_child(const uint8_t* data,const Mp4Box& parent,const char* type,Mp4Box& found){
    uint32_t p=parent.data;Mp4Box b;
    while(p<parent.end){if(!mp4_next_box(data,parent.end,p,b))return false;if(mp4_type(b,type)){found=b;return true;}}
    return false;
}
static uint64_t mp4_duration_ms(uint64_t duration,uint32_t scale){
    if(!scale)return 0;uint64_t whole=duration/scale,rem=duration%scale;
    if(whole>0xFFFFFFFFFFFFULL)return 0xFFFFFFFFFFFFFFFFULL;
    return whole*1000+(rem*1000)/scale;
}
static void mp4_parse_movie_header(const uint8_t* data,const Mp4Box& b,uint64_t& ms){
    uint32_t n=b.end-b.data;if(n<20)return;uint8_t v=data[b.data];uint32_t scale;uint64_t dur;
    if(v==1){if(n<32)return;scale=mp4_be32(data+b.data+20);dur=mp4_be64(data+b.data+24);}
    else {scale=mp4_be32(data+b.data+12);dur=mp4_be32(data+b.data+16);}
    ms=mp4_duration_ms(dur,scale);
}
static void mp4_parse_track(const uint8_t* data,const Mp4Box& trak,Mp4TrackInfo& t){
    t.handler[0]=t.codec[0]=0;t.width=t.height=0;t.duration_ms=0;
    Mp4Box b,mdia,mdhd,hdlr,minf,stbl,stsd,tkhd;
    if(mp4_find_child(data,trak,"tkhd",tkhd)&&tkhd.end-tkhd.data>=8){
        t.width=mp4_be32(data+tkhd.end-8)>>16;t.height=mp4_be32(data+tkhd.end-4)>>16;
    }
    if(!mp4_find_child(data,trak,"mdia",mdia))return;
    if(mp4_find_child(data,mdia,"hdlr",hdlr)&&hdlr.end-hdlr.data>=12){
        for(int i=0;i<4;i++)t.handler[i]=(char)data[hdlr.data+8+i];t.handler[4]=0;
    }
    if(mp4_find_child(data,mdia,"mdhd",mdhd)&&mdhd.end-mdhd.data>=20){
        uint8_t v=data[mdhd.data];uint32_t scale;uint64_t dur;
        if(v==1&&mdhd.end-mdhd.data>=32){scale=mp4_be32(data+mdhd.data+20);dur=mp4_be64(data+mdhd.data+24);}
        else {scale=mp4_be32(data+mdhd.data+12);dur=mp4_be32(data+mdhd.data+16);}
        t.duration_ms=mp4_duration_ms(dur,scale);
    }
    if(mp4_find_child(data,mdia,"minf",minf)&&mp4_find_child(data,minf,"stbl",stbl)&&mp4_find_child(data,stbl,"stsd",stsd)&&stsd.end-stsd.data>=8){
        uint32_t p=stsd.data+8;Mp4Box entry;
        if(mp4_next_box(data,stsd.end,p,entry)&&entry.end-entry.start>=16){
            for(int i=0;i<4;i++)t.codec[i]=(char)data[entry.start+4+i];t.codec[4]=0;
            if((t.handler[0]=='v'&&entry.end-entry.start>=36)&&(!t.width||!t.height)){
                t.width=((uint32_t)data[entry.start+32]<<8)|data[entry.start+33];
                t.height=((uint32_t)data[entry.start+34]<<8)|data[entry.start+35];
            }
        }
    }
    (void)b;
}
static bool mp4_probe(const uint8_t* data,uint32_t size,Mp4Info& out){
    if(!data||size<16)return false;
    out.track_count=0;out.duration_ms=0;
    for(int i=0;i<4;i++){out.tracks[i].handler[0]=0;out.tracks[i].codec[0]=0;out.tracks[i].width=out.tracks[i].height=0;out.tracks[i].duration_ms=0;}
    bool ftyp=false,moov=false;uint32_t pos=0;Mp4Box top;
    while(pos<size){
        if(!mp4_next_box(data,size,pos,top))return false;
        if(mp4_type(top,"ftyp"))ftyp=true;
        if(mp4_type(top,"moov")){
            moov=true;uint32_t p=top.data;Mp4Box child;
            while(p<top.end){
                if(!mp4_next_box(data,top.end,p,child))return false;
                if(mp4_type(child,"mvhd"))mp4_parse_movie_header(data,child,out.duration_ms);
                else if(mp4_type(child,"trak")){
                    if(out.track_count<4)mp4_parse_track(data,child,out.tracks[out.track_count]);
                    if(out.track_count<4)out.track_count++;
                }
            }
        }
    }
    return ftyp&&moov;
}

#endif
