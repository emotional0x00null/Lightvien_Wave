/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "firelight_runner.h"
#include "../graphics.h"

FireLightRunner::FireLightRunner() : Window("FireLight",120,80,360,280){
    cmd_count=0;
    source_filename[0]=0;
}

void FireLightRunner::LoadProgram(const char* win_title, const firelight::DrawCmd* draw_cmds,
                                   int draw_count, const char* filename){
    SetTitle(win_title&&win_title[0]?win_title:"FireLight");
    cmd_count = draw_count>firelight::MAX_DRAW_CMDS ? firelight::MAX_DRAW_CMDS : draw_count;
    for(int i=0;i<cmd_count;i++) cmds[i]=draw_cmds[i];
    int i=0; while(filename&&filename[i]&&i<31){ source_filename[i]=filename[i]; i++; } source_filename[i]=0;
    Open();
}

void FireLightRunner::DrawContent(){
    /* İçerik alanı (bkz. gui.h Window::Draw): x+2,y+26,w-4,h-28 */
    int cx=x+2, cy=y+26, cw=w-4, ch=h-28;
    DrawRect(cx,cy,cw,ch,0x101010); /* her zaman bir temel renkle başla, script hiç 'clear' çağırmasa bile çöp ekran kalmasın */

    for(int i=0;i<cmd_count;i++){
        firelight::DrawCmd& c=cmds[i];
        switch(c.type){
            case firelight::D_CLEAR:
                DrawRect(cx,cy,cw,ch,c.color);
                break;
            case firelight::D_RECT: {
                int rx=cx+c.x, ry=cy+c.y, rw=c.w, rh=c.h;
                /* içerik sınırlarının dışına taşmasın diye kırp */
                if(rx<cx){ rw-=(cx-rx); rx=cx; }
                if(ry<cy){ rh-=(cy-ry); ry=cy; }
                if(rw>0 && rh>0 && rx<cx+cw && ry<cy+ch){
                    if(rx+rw>cx+cw) rw=cx+cw-rx;
                    if(ry+rh>cy+ch) rh=cy+ch-ry;
                    if(rw>0&&rh>0) DrawRect(rx,ry,rw,rh,c.color);
                }
                break;
            }
            case firelight::D_PIXEL: {
                int px=cx+c.x, py=cy+c.y;
                if(px>=cx&&px<cx+cw&&py>=cy&&py<cy+ch) PutPixel(px,py,c.color);
                break;
            }
            case firelight::D_TEXT: {
                int tx=cx+c.x, ty=cy+c.y;
                if(tx>=cx-200&&tx<cx+cw&&ty>=cy&&ty<cy+ch) DrawString(tx,ty,c.text,c.color);
                break;
            }
        }
    }

    if(cmd_count>=firelight::MAX_DRAW_CMDS)
        DrawString(cx+2,cy+ch-10,"(draw command limit reached)",0xFF8844);
}
