/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "mp4viewer.h"
#include "../kernel/vfs.h"

extern VFS g_vfs;

static int mp4_copy_text(char* dst,const char* src,int cap){int i=0;while(src[i]&&i<cap-1){dst[i]=src[i];i++;}dst[i]=0;return i;}
static int mp4_u32_text(uint32_t n,char* dst){
    char tmp[12];int count=0;if(!n)tmp[count++]='0';while(n&&count<11){tmp[count++]='0'+n%10;n/=10;}
    for(int i=0;i<count;i++)dst[i]=tmp[count-1-i];dst[count]=0;return count;
}

Mp4Viewer::Mp4Viewer():Window("MP4 Viewer",150,90,620,420){
    valid=false;filename[0]=0;info.track_count=0;info.duration_ms=0;
}

bool Mp4Viewer::OpenVfsNode(int node){
    if(node<0||node>=g_vfs.node_count||!g_vfs.nodes[node].used||g_vfs.nodes[node].type!=VFS_FILE)return false;
    const char* name=g_vfs.nodes[node].name;int n=0;while(name[n])n++;
    if(n<4||name[n-4]!='.')return false;
    char a=name[n-3],b=name[n-2],c=name[n-1];
    if(a>='A'&&a<='Z')a=(char)(a-'A'+'a');if(b>='A'&&b<='Z')b=(char)(b-'A'+'a');if(c>='A'&&c<='Z')c=(char)(c-'A'+'a');
    if(a!='m'||b!='p'||c!='4')return false;
    mp4_copy_text(filename,name,sizeof(filename));
    const uint8_t* bytes=(const uint8_t*)g_vfs.GetData(node);
    valid=mp4_probe(bytes,g_vfs.nodes[node].size,info);
    SetTitle("MP4 Viewer");
    return true;
}

void Mp4Viewer::DrawContent(){
    DrawGradientV(x+2,y+27,w-4,20,0xE8EDF3,0xCDD6E0);
    DrawRect(x+2,y+46,w-4,1,0x8795A4);
    DrawString(x+8,y+33,filename,0x263746);
    DrawRect(x+8,y+54,w-16,h-91,0xF7F9FC);
    DrawRectBorder(x+8,y+54,w-16,h-91,0xAAB4C0);
    if(!valid){
        DrawStringCentered(x+w/2,y+105,"Invalid or unsupported MP4 container",0xA02020);
        DrawStringCentered(x+w/2,y+126,"The file must contain ftyp and moov boxes",0x506070);
        DrawStringCentered(x+w/2,y+160,"Playback needs H.264/AAC software decoders",0x805010);
        return;
    }
    DrawString(x+22,y+68,"Container: ISO Base Media / MP4",0x203040);
    char duration[40];
    uint64_t seconds=info.duration_ms/1000;uint32_t minutes=(uint32_t)(seconds/60);uint32_t secs=(uint32_t)(seconds%60);
    int p=0;p+=mp4_copy_text(duration,"Duration: ",sizeof(duration));
    p+=mp4_u32_text(minutes,duration+p);duration[p++]=':';duration[p++]=(char)('0'+secs/10);duration[p++]=(char)('0'+secs%10);
    duration[p]=0;DrawString(x+22,y+88,duration,0x203040);

    DrawString(x+22,y+116,"Tracks:",0x203040);
    if(!info.track_count)DrawString(x+36,y+137,"No media tracks found",0x707880);
    for(uint32_t i=0;i<info.track_count&&i<4;i++){
        const Mp4TrackInfo& t=info.tracks[i];int yy=y+137+(int)i*30;
        bool video=t.handler[0]=='v',audio=t.handler[0]=='s';
        DrawString(x+36,yy,video?"VIDEO":audio?"AUDIO":"TRACK",video?0x2060A0:audio?0x207040:0x606060);
        DrawString(x+100,yy,t.codec[0]?t.codec:"????",0x303840);
        if(video){
            char dim[28];int d=mp4_u32_text(t.width,dim);dim[d++]='x';d+=mp4_u32_text(t.height,dim+d);dim[d]=0;
            DrawString(x+170,yy,dim,0x505860);
        }
    }
    DrawRect(x+16,y+h-61,w-32,1,0xC0C8D0);
    DrawString(x+22,y+h-49,"Metadata reader is active; video/audio playback is not",0x705820);
    DrawString(x+22,y+h-34,"implemented yet (no H.264/AAC decoder in the kernel).",0x705820);
}
