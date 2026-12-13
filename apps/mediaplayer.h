/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef LIGHTVIEN_MEDIAPLAYER_H
#define LIGHTVIEN_MEDIAPLAYER_H
/*
 * apps/mediaplayer.h — Media Player
 * Plays .mp3 (minimp3) and PCM .wav through AC97, streaming from either a CandleFS file or
 * straight off a CD/DVD/ISO (kernel/iso9660.h), so files of any size work.
 * .mp4/.m4a/.mov: container is parsed and shown (tracks, codecs, size, length); H.264/AAC decoding
 * is not implemented yet and the player says so instead of faking playback.
 */
#include "../gui.h"
#include "../kernel/vfs.h"
#include "../kernel/sound.h"
#include "../kernel/iso9660.h"
#include "minimp3.h"
#include "mp4.h"

/* Set by the file manager / shell, consumed by MediaPlayer::OpenRequest */
struct MediaRequest { bool pending; int kind; int node; uint32_t extent,size; char name[64]; };
inline MediaRequest g_media_req={false,0,-1,0,0,{0}};

struct MediaSrc {
    int kind;                    /* 0 none, 1 CandleFS node, 2 ISO extent */
    int node; uint32_t extent,size;
    uint32_t read(uint32_t off,uint8_t* buf,uint32_t len){
        if(off>=size) return 0;
        if(len>size-off) len=size-off;
        if(kind==1){ const char* d=g_vfs.GetData(node); if(!d) return 0; for(uint32_t i=0;i<len;i++) buf[i]=(uint8_t)d[off+i]; return len; }
        if(kind==2) return g_iso.read(extent,size,off,buf,len);
        return 0;
    }
};

struct MediaPlayer : public Window {
    enum { F_NONE, F_MP3, F_WAV, F_MP4 };
    MediaSrc src; int fmt;
    char name[64]; char status[64]; char lines[5][64]; int nlines;
    bool playing, paused;
    uint32_t pos, data_start, data_end;           /* byte positions in the file */
    uint32_t played_ms, dur_ms;
    int volume;                                   /* 0..100 */
    static const int BUF=16384;
    uint8_t buf[BUF]; uint32_t buf_start, buf_len;
    mp3dec_t dec; int wav_ch, wav_rate;
    uint32_t last_err;

    MediaPlayer():Window("Media Player",120,90,440,270){
        fmt=F_NONE; src.kind=0; name[0]=0; status[0]=0; nlines=0;
        playing=paused=false; pos=data_start=data_end=0; played_ms=dur_ms=0; volume=80;
        buf_start=buf_len=0; wav_ch=2; wav_rate=44100; last_err=0;
        set_status("Open an .mp3 / .wav / .mp4 file");
    }
    static void cpy(char* d,const char* s,int cap){ int i=0; while(s[i]&&i<cap-1){d[i]=s[i];i++;} d[i]=0; }
    void set_status(const char* s){ cpy(status,s,sizeof status); }
    void addline(const char* s){ if(nlines<5) cpy(lines[nlines++],s,64); }
    static void catn(char* d,uint32_t v){ int n=0; while(d[n]) n++; char t[12]; int k=0; if(!v) t[k++]='0'; while(v){t[k++]=(char)('0'+v%10);v/=10;} while(k) d[n++]=t[--k]; d[n]=0; }
    static void cat(char* d,const char* s){ int n=0; while(d[n]) n++; int i=0; while(s[i]&&n<62) d[n++]=s[i++]; d[n]=0; }
    static char lc(char c){ return (c>='A'&&c<='Z')?(char)(c-'A'+'a'):c; }
    static bool ext_is(const char* n,const char* e){ int l=0; while(n[l]) l++; int el=0; while(e[el]) el++; if(l<el+1||n[l-el-1]!='.') return false; for(int i=0;i<el;i++) if(lc(n[l-el+i])!=e[i]) return false; return true; }
    static bool IsMediaName(const char* n){ return ext_is(n,"mp3")||ext_is(n,"wav")||ext_is(n,"mp4")||ext_is(n,"m4a")||ext_is(n,"m4v")||ext_is(n,"mov"); }

    bool fill(uint32_t at){                       /* make sure buf covers `at` */
        if(buf_len && at>=buf_start && at<buf_start+buf_len) return true;
        buf_start=at; buf_len=src.read(at,buf,BUF); return buf_len>0;
    }
    uint32_t be32(const uint8_t* p){ return mp4_be32(p); }
    uint32_t le32(const uint8_t* p){ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

    void Reset(){ playing=paused=false; pos=0; played_ms=0; dur_ms=0; buf_len=0; nlines=0; fmt=F_NONE; }

    bool OpenRequest(){
        if(!g_media_req.pending) return false;
        g_media_req.pending=false;
        Reset(); src.kind=g_media_req.kind; src.node=g_media_req.node; src.extent=g_media_req.extent; src.size=g_media_req.size;
        cpy(name,g_media_req.name,sizeof name);
        if(src.kind==1 && src.node>=0 && src.node<CFS_MAX_INODES) src.size=g_vfs.nodes[src.node].size;
        if(ext_is(name,"mp3")) OpenMp3();
        else if(ext_is(name,"wav")) OpenWav();
        else OpenMp4();
        if(fmt==F_MP3||fmt==F_WAV) Play();
        return true;
    }

    void OpenMp3(){
        fmt=F_MP3; data_start=0; data_end=src.size;
        uint8_t h[10];
        if(src.read(0,h,10)==10 && h[0]=='I'&&h[1]=='D'&&h[2]=='3')
            data_start=10+(((uint32_t)(h[6]&0x7F)<<21)|((uint32_t)(h[7]&0x7F)<<14)|((uint32_t)(h[8]&0x7F)<<7)|(h[9]&0x7F));
        if(data_start>=src.size) data_start=0;
        pos=data_start; mp3dec_init(&dec);
        /* estimate length from the first frame's bitrate */
        fill(pos); mp3dec_t t; mp3dec_init(&t); int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; mp3dec_frame_info_t fi={0};
        if(buf_len>0){ mp3dec_decode_frame(&t,buf+(pos-buf_start),(int)(buf_len-(pos-buf_start)),pcm,&fi); }
        if(fi.bitrate_kbps>0){ dur_ms=(uint32_t)((uint64_t)(data_end-data_start)*8/fi.bitrate_kbps); }
        char l[64]; l[0]=0; cat(l,"MP3  "); catn(l,(uint32_t)fi.hz); cat(l," Hz  "); catn(l,(uint32_t)fi.bitrate_kbps); cat(l," kbit/s"); addline(l);
        l[0]=0; cat(l,fi.channels==1?"Mono":"Stereo"); addline(l);
        set_status("Ready");
    }
    void OpenWav(){
        fmt=F_NONE;
        uint8_t h[512]; uint32_t n=src.read(0,h,512);
        if(n<44||h[0]!='R'||h[1]!='I'||h[2]!='F'||h[3]!='F'||h[8]!='W'||h[9]!='A'||h[10]!='V'||h[11]!='E'){ set_status("Not a valid WAV file"); return; }
        uint32_t p=12; bool got_fmt=false; uint32_t fmtcode=0,bits=0;
        while(p+8<=n){
            uint32_t sz=le32(h+p+4);
            if(h[p]=='f'&&h[p+1]=='m'&&h[p+2]=='t'&&h[p+3]==' '){ fmtcode=h[p+8]|(h[p+9]<<8); wav_ch=h[p+10]|(h[p+11]<<8); wav_rate=(int)le32(h+p+12); bits=h[p+22]|(h[p+23]<<8); got_fmt=true; }
            else if(h[p]=='d'&&h[p+1]=='a'&&h[p+2]=='t'&&h[p+3]=='a'){ data_start=p+8; data_end=data_start+sz; if(data_end>src.size) data_end=src.size; break; }
            p+=8+sz+(sz&1);
        }
        if(!got_fmt||data_start==0){ set_status("WAV: no audio data"); return; }
        if(fmtcode!=1||bits!=16||(wav_ch!=1&&wav_ch!=2)){ set_status("Only 16-bit PCM WAV is supported"); return; }
        fmt=F_WAV; pos=data_start;
        dur_ms=(uint32_t)((uint64_t)(data_end-data_start)*1000/((uint64_t)wav_rate*wav_ch*2));
        char l[64]; l[0]=0; cat(l,"WAV  16-bit PCM  "); catn(l,(uint32_t)wav_rate); cat(l," Hz"); addline(l);
        addline(wav_ch==1?"Mono":"Stereo"); set_status("Ready");
    }
    void OpenMp4(){
        fmt=F_MP4; /* find the moov box without loading the whole file */
        uint32_t off=0; uint8_t h[16]; static uint8_t moov[256*1024]; bool ok=false; uint32_t mlen=0;
        while(off+8<=src.size){
            if(src.read(off,h,16)<8) break;
            uint64_t sz=be32(h); uint32_t hdr=8;
            if(sz==1){ sz=((uint64_t)be32(h+8)<<32)|be32(h+12); hdr=16; } else if(sz==0) sz=src.size-off;
            if(sz<hdr) break;
            if(h[4]=='m'&&h[5]=='o'&&h[6]=='o'&&h[7]=='v'){
                if(sz<=sizeof moov-16){ const uint8_t ft[16]={0,0,0,16,'f','t','y','p','i','s','o','m',0,0,0,0}; for(int q=0;q<16;q++) moov[q]=ft[q]; mlen=(uint32_t)sz; ok=(src.read(off,moov+16,mlen)==mlen); mlen+=16; }   /* probe wants ftyp+moov */
                break;
            }
            off=(uint32_t)(off+sz); if(sz>0xFFFFFFFFull) break;
        }
        Mp4Info mi; bool parsed=ok && mp4_probe(moov,mlen,mi);
        if(!parsed){ addline("Could not read MP4 header"); set_status("Unsupported or damaged file"); return; }
        dur_ms=(uint32_t)mi.duration_ms;
        bool has_aac=false,has_vid=false;
        for(uint32_t i=0;i<mi.track_count&&i<4;i++){
            char l[64]; l[0]=0; const Mp4TrackInfo& t=mi.tracks[i];
            if(t.handler[0]=='v'){ has_vid=true; cat(l,"Video  "); cat(l,t.codec); cat(l,"  "); catn(l,t.width); cat(l,"x"); catn(l,t.height); }
            else if(t.handler[0]=='s'){ has_aac=true; cat(l,"Audio  "); cat(l,t.codec); }
            else { cat(l,t.handler); cat(l,"  "); cat(l,t.codec); }
            addline(l);
        }
        (void)has_aac; (void)has_vid;
        set_status("MP4: video/AAC decoder not available yet");
    }

    bool done_decoding=false;
    uint32_t shown_ms(){ uint32_t q=(uint32_t)snd_stream_queued()*2048u*1000u/48000u; return played_ms>q?played_ms-q:0; }
    void Play(){
        if(fmt!=F_MP3&&fmt!=F_WAV) return;
        sound_init();
        if(!g_ac97_ok){ set_status("No audio device (add -device AC97)"); playing=false; return; }
        if(pos>=data_end||pos<data_start){ pos=data_start; played_ms=0; }
        if(fmt==F_MP3) mp3dec_init(&dec);
        if(!snd_stream_begin()){ set_status("Audio init failed"); return; }
        done_decoding=false; playing=true; paused=false; set_status("Playing");
    }
    void Pause(){
        if(!playing) return;
        uint32_t t=shown_ms(); snd_stream_stop(); playing=false; paused=true; set_status("Paused");
        /* resume from where the listener actually was, not from what was decoded ahead */
        if(dur_ms>0){ uint32_t span=data_end-data_start; pos=data_start+(uint32_t)((uint64_t)span*(t>dur_ms?dur_ms:t)/dur_ms); if(fmt==F_WAV) pos&=~((uint32_t)(wav_ch*2)-1); }
        played_ms=t;
    }
    void Stop(){ snd_stream_stop(); playing=false; paused=false; pos=data_start; played_ms=0; set_status("Stopped"); }
    void Seek(int pct){
        if(fmt!=F_MP3&&fmt!=F_WAV) return;
        uint32_t span=data_end-data_start; uint32_t np=data_start+(uint32_t)((uint64_t)span*pct/100);
        if(fmt==F_WAV){ np&=~((uint32_t)(wav_ch*2)-1); }
        pos=np; played_ms=(uint32_t)((uint64_t)dur_ms*pct/100); if(fmt==F_MP3) mp3dec_init(&dec);
        buf_len=0; done_decoding=false;
        if(playing){ snd_stream_begin(); }
    }
    void Toggle(){ if(playing) Pause(); else Play(); }

    void Tick(){
        if(!playing) return;
        if(done_decoding){ if(snd_stream_idle()){ snd_stream_stop(); playing=false; paused=false; pos=data_start; played_ms=0; set_status("Finished"); } return; }
        for(int n=0;n<24&&snd_stream_has_room();n++){
            if(pos>=data_end){ snd_stream_flush(); done_decoding=true; return; }
            int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; int samples=0, ch=2, hz=44100;
            if(fmt==F_MP3){
                if(!buf_len || pos<buf_start || pos+4096>buf_start+buf_len) { buf_start=pos; buf_len=src.read(pos,buf,BUF); }
                if(buf_len==0){ snd_stream_stop(); playing=false; set_status("Read error"); return; }
                uint32_t avail=buf_len-(pos-buf_start);
                mp3dec_frame_info_t fi={0};
                samples=mp3dec_decode_frame(&dec,buf+(pos-buf_start),(int)avail,pcm,&fi);
                if(fi.frame_bytes<=0){ pos++; continue; }
                pos+=fi.frame_bytes; ch=fi.channels; hz=fi.hz;
            }else{
                uint32_t want=1152u*wav_ch*2; if(want>sizeof pcm) want=sizeof pcm;
                uint32_t got=src.read(pos,(uint8_t*)pcm,want>data_end-pos?data_end-pos:want);
                if(got==0){ snd_stream_stop(); playing=false; set_status("Read error"); return; }
                pos+=got; samples=(int)(got/(wav_ch*2)); ch=wav_ch; hz=wav_rate;
            }
            if(samples>0){
                if(volume<100) for(int i=0;i<samples*ch;i++) pcm[i]=(int16_t)((int)pcm[i]*volume/100);
                snd_stream_push(pcm,samples,ch,hz);
                played_ms+=(uint32_t)((uint64_t)samples*1000/hz);
            }
        }
    }

    static void fmt_time(char* o,uint32_t ms){ uint32_t s=ms/1000; o[0]=0; catn(o,s/60); cat(o,":"); if(s%60<10) cat(o,"0"); catn(o,s%60); }

    void DrawContent() override {
        int ox=x+2, oy=y+26, cw=w-4;
        DrawRect(ox,oy,cw,h-28,0x0A0A14);
        DrawGradientV(ox,oy,cw,22,LerpColor(0x0A0A14,WP_FrameFoc(),18,100),0x0A0A14);
        DrawStringCentered(x+w/2,oy+7,name[0]?name:"No file",0xE0E8FF);
        /* info panel */
        DrawRect(ox+8,oy+30,cw-16,84,0x10101C); DrawRectBorder(ox+8,oy+30,cw-16,84,0x24243A);
        for(int i=0;i<nlines;i++) DrawString(ox+16,oy+38+i*14,lines[i],0x9FB4D8);
        if(playing){  /* tiny level bars driven by position */
            for(int b=0;b<16;b++){ int bh=4+(int)((pos*7+b*b*13+played_ms/40*(b+3))%38); DrawRect(ox+cw-24-b*8-8,oy+110-bh,5,bh,LerpColor(WP_FrameFoc(),0xFFFFFF,b*4,100)); }
        }
        /* seek bar */
        int by=oy+124; int bw=cw-16;
        DrawRect(ox+8,by,bw,8,0x1A1A2A);
        if(dur_ms>0){ uint32_t f=(uint32_t)((uint64_t)bw*(shown_ms()>dur_ms?dur_ms:shown_ms())/dur_ms); DrawRect(ox+8,by,(int)f,8,WP_FrameFoc()); }
        char a[16],b[16],t[40]; fmt_time(a,shown_ms()); fmt_time(b,dur_ms); t[0]=0; cat(t,a); cat(t," / "); cat(t,b);
        DrawString(ox+8,by+14,t,0x8090B0);
        /* buttons */
        int cy=oy+160;
        DrawGradientV(ox+8,cy,70,26,playing?0x884400:0x224488,playing?0x441100:0x112244); DrawBevel(ox+8,cy,70,26,true);
        DrawStringCentered(ox+8+35,cy+9,playing?"Pause":"Play",0xFFFFFF);
        DrawGradientV(ox+84,cy,60,26,0x1A1A2A,0x0A0A14); DrawBevel(ox+84,cy,60,26,true); DrawStringCentered(ox+84+30,cy+9,"Stop",0xC0C8E0);
        DrawGradientV(ox+150,cy,26,26,0x1A1A2A,0x0A0A14); DrawBevel(ox+150,cy,26,26,true); DrawStringCentered(ox+163,cy+9,"-",0xC0C8E0);
        DrawGradientV(ox+180,cy,26,26,0x1A1A2A,0x0A0A14); DrawBevel(ox+180,cy,26,26,true); DrawStringCentered(ox+193,cy+9,"+",0xC0C8E0);
        char v[24]; v[0]=0; cat(v,"Vol "); catn(v,(uint32_t)volume); cat(v,"%"); DrawString(ox+214,cy+9,v,0x8090B0);
        DrawGradientV(ox+cw-96,cy,88,26,0x345B88,0x203A60); DrawBevel(ox+cw-96,cy,88,26,true); DrawStringCentered(ox+cw-52,cy+9,"Browse...",0xFFFFFF);
        DrawString(ox+8,oy+h-28-20,status,fmt==F_MP4?0xE0B060:0x7186A0);
    }
    bool want_browse=false;
    void OnClickContent(int mx,int my) override {
        int ox=x+2, oy=y+26, cw=w-4, by=oy+124, cy=oy+160;
        if(my>=by-4&&my<=by+12&&mx>=ox+8&&mx<=ox+cw-8){ Seek((mx-(ox+8))*100/(cw-16)); return; }
        if(my>=cy&&my<=cy+26){
            if(mx>=ox+8&&mx<=ox+78) Toggle();
            else if(mx>=ox+84&&mx<=ox+144) Stop();
            else if(mx>=ox+150&&mx<=ox+176){ volume-=10; if(volume<0) volume=0; }
            else if(mx>=ox+180&&mx<=ox+206){ volume+=10; if(volume>100) volume=100; }
            else if(mx>=ox+cw-96&&mx<=ox+cw-8) want_browse=true;
        }
    }
    void KeyPress(unsigned int cp){ if(cp==' ') Toggle(); }
};
#endif
