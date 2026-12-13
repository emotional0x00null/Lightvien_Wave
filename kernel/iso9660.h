/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef LIGHTVIEN_ISO9660_H
#define LIGHTVIEN_ISO9660_H
/*
 * kernel/iso9660.h — read-only ISO 9660 filesystem (with Joliet long names when present).
 * Files are never copied into RAM: callers read byte ranges straight from the disc, so
 * multi-megabyte music/video files work even though the CandleFS volume only holds small files.
 */
#include <stdint.h>
#include "../drivers/atapi.h"

struct IsoEntry { char name[64]; uint32_t extent, size; bool dir; };

struct IsoVolume {
    bool     mounted; bool joliet;
    uint32_t root_extent, root_size, gen;
    char     label[33];
    uint8_t  cache[2048*8]; uint32_t cache_lba; bool cache_ok;     /* small read-ahead: 8 sectors */

    static uint32_t le32(const uint8_t* p){ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

    bool read_sectors(uint32_t lba,uint32_t n,uint8_t* out){
        for(uint32_t i=0;i<n;){
            uint32_t chunk=n-i; if(chunk>8) chunk=8;
            if(!g_cd.read(lba+i,chunk,out+i*2048)) return false;
            i+=chunk;
        }
        return true;
    }
    bool mount(){
        mounted=false; joliet=false; cache_ok=false; label[0]=0;
        if(!g_cd.media) return false;
        static uint8_t sec[2048];
        bool have_pvd=false;
        for(uint32_t s=16;s<40;s++){
            if(!read_sectors(s,1,sec)) return false;
            if(!(sec[1]=='C'&&sec[2]=='D'&&sec[3]=='0'&&sec[4]=='0'&&sec[5]=='1')) continue;
            if(sec[0]==255) break;
            bool is_joliet=(sec[0]==2 && sec[88]=='%' && sec[89]=='/' && (sec[90]=='@'||sec[90]=='C'||sec[90]=='E'));
            if(sec[0]==1 && !have_pvd){ have_pvd=true; root_extent=le32(sec+156+2); root_size=le32(sec+156+10);
                int n=0; for(int i=0;i<32;i++) label[n++]=(char)sec[40+i]; label[n]=0; while(n>0&&label[n-1]==' ') label[--n]=0; }
            if(is_joliet){ joliet=true; root_extent=le32(sec+156+2); root_size=le32(sec+156+10); }
        }
        if(!have_pvd) return false;
        mounted=true; gen=g_cd.media_gen; return true;
    }
    void unmount(){ mounted=false; cache_ok=false; }

    /* List a directory. Returns entry count. */
    int list(uint32_t extent,uint32_t size,IsoEntry* out,int max){
        if(!mounted||size==0||size>(1u<<20)) return 0;
        static uint8_t dir[2048*8];
        int count=0; uint32_t done=0;
        while(done<size && count<max){
            uint32_t chunk=((size-done)+2047)/2048; if(chunk>8) chunk=8;
            if(!read_sectors(extent+done/2048,chunk,dir)) break;
            uint32_t span=chunk*2048, pos=0;
            while(pos<span && count<max){
                uint8_t len=dir[pos];
                if(len==0){ pos=(pos/2048+1)*2048; continue; }                /* padding to next sector */
                if(pos+len>span) break;
                const uint8_t* r=dir+pos; uint8_t nl=r[32]; const uint8_t* nm=r+33;
                bool special=(nl==1&&(nm[0]==0||nm[0]==1));
                if(!special && nl>0){
                    IsoEntry& e=out[count]; int o=0;
                    if(joliet){ for(int i=0;i+1<nl&&o<62;i+=2){ uint16_t c=(uint16_t)((nm[i]<<8)|nm[i+1]); e.name[o++]=(c<0x80&&c>=32)?(char)c:'_'; } }
                    else { for(int i=0;i<nl&&o<62;i++){ char c=(char)nm[i]; if(c==';') break; e.name[o++]=c; } if(o>0&&e.name[o-1]=='.') o--; }
                    e.name[o]=0;
                    e.extent=le32(r+2); e.size=le32(r+10); e.dir=(r[25]&2)!=0;
                    if(o>0) count++;
                }
                pos+=len;
            }
            done+=chunk*2048;
        }
        return count;
    }
    /* Read a byte range of a file. Returns bytes read. */
    uint32_t read(uint32_t extent,uint32_t fsize,uint32_t off,uint8_t* out,uint32_t len){
        if(!mounted||off>=fsize) return 0;
        if(len>fsize-off) len=fsize-off;
        uint32_t done=0;
        while(done<len){
            uint32_t abs=off+done, lba=extent+abs/2048, in=abs%2048;
            uint32_t base=lba&~7u;                                           /* 8-sector aligned read-ahead */
            if(!cache_ok||cache_lba!=base){
                uint32_t n=8; if(base+n>g_cd.sectors) n=g_cd.sectors-base;
                if(!g_cd.read(base,n,cache)) return done;
                cache_lba=base; cache_ok=true;
            }
            uint32_t off_in=(lba-base)*2048+in, avail=8*2048-off_in;
            uint32_t n=len-done; if(n>avail) n=avail;
            for(uint32_t i=0;i<n;i++) out[done+i]=cache[off_in+i];
            done+=n;
        }
        return done;
    }
};
inline IsoVolume g_iso;
#endif
