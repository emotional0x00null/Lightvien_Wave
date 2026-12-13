/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "imageviewer.h"
#include "png.h"
#include "../kernel/vfs.h"

extern VFS g_vfs;

ImageViewer::ImageViewer():Window("PNG Image Viewer",120,70,720,560){
    image_w=image_h=0;pixels=0;image_ok=false;
    status[0]=0;
}

bool ImageViewer::OpenVfsNode(int node){
    if(node<0||node>=g_vfs.node_count||!g_vfs.nodes[node].used||g_vfs.nodes[node].type!=VFS_FILE)return false;
    const char* name=g_vfs.nodes[node].name;int n=0;while(name[n])n++;
    if(n<4||name[n-4]!='.')return false;
    char a=name[n-3],b=name[n-2],c=name[n-1];
    if(a>='A'&&a<='Z')a=(char)(a-'A'+'a');
    if(b>='A'&&b<='Z')b=(char)(b-'A'+'a');
    if(c>='A'&&c<='Z')c=(char)(c-'A'+'a');
    if(a!='p'||b!='n'||c!='g')return false;

    const uint8_t* bytes=(const uint8_t*)g_vfs.GetData(node);
    image_ok=png_decode(bytes,g_vfs.nodes[node].size,image_w,image_h,pixels);
    if(image_ok){
        int p=0;const char* prefix="PNG  ";while(prefix[p]){status[p]=prefix[p];p++;}
        const char* s=name;while(*s&&p<45)status[p++]=*s++;
        status[p]=0;
    } else {
        const char* msg="PNG unsupported or damaged";int i=0;while(msg[i]){status[i]=msg[i];i++;}status[i]=0;
        image_w=image_h=0;pixels=0;
    }
    SetTitle("PNG Image Viewer");
    return true;
}

void ImageViewer::DrawContent(){
    DrawGradientV(x+2,y+27,w-4,20,0xECE9D8,0xD4D0C8);
    DrawRect(x+2,y+46,w-4,1,0xA09888);
    DrawString(x+8,y+33,status,0x303840);

    int vx=x+7,vy=y+51,vw=w-14,vh=h-76;
    if(vw<1||vh<1)return;
    DrawRect(vx,vy,vw,vh,0xF0F0F0);
    for(int cy=0;cy<vh;cy+=16)for(int cx=0;cx<vw;cx+=16)
        if(((cx/16)+(cy/16))&1)DrawRect(vx+cx,vy+cy,(cx+16>vw)?vw-cx:16,(cy+16>vh)?vh-cy:16,0xD8D8D8);
    DrawRectBorder(vx,vy,vw,vh,0x707070);

    if(!image_ok||!pixels){
        DrawStringCentered(x+w/2,y+h/2-4,"Cannot decode this PNG",0xA02020);
        return;
    }
    uint32_t dw=image_w,dh=image_h;
    if(dw>(uint32_t)(vw-8)||dh>(uint32_t)(vh-8)){
        uint32_t sx=(uint32_t)(vw-8)*1000/image_w;
        uint32_t sy=(uint32_t)(vh-8)*1000/image_h;
        uint32_t scale=sx<sy?sx:sy;if(!scale)scale=1;
        dw=image_w*scale/1000;dh=image_h*scale/1000;
        if(!dw)dw=1;if(!dh)dh=1;
    }
    int ox=vx+((int)vw-(int)dw)/2,oy=vy+((int)vh-(int)dh)/2;
    for(uint32_t yy=0;yy<dh;yy++){
        uint32_t sy=yy*image_h/dh;int by=oy+(int)yy;
        if(by<0||by>=(int)SH)continue;
        for(uint32_t xx=0;xx<dw;xx++){
            int bx=ox+(int)xx;if(bx<0||bx>=(int)SW)continue;
            uint32_t sx=xx*image_w/dw;
            /* pixels[] artık 0xAARRGGBB (gerçek alfa) — çoğu fotoğraf zaten
             * tam opak (a=255) olduğu için bu PutPixelAlpha ile eski
             * davranışla görsel olarak aynı sonucu verir, ama şeffaf PNG'ler
             * için artık doğru harmanlanır. */
            PutPixelAlpha(bx,by,pixels[sy*image_w+sx]);
        }
    }
}
