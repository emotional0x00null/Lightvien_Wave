/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef TIMEMACHINE_APP_H
#define TIMEMACHINE_APP_H
/*
 * apps/timemachine.h — Time Machine window
 * Left: restore points. Right: read-only browser of the selected point.
 */
#include "../gui.h"
#include "../kernel/timemachine.h"
#include "../kernel/acpi.h"
#include "../theme.h"
#include "../lang.h"
#include "../toast.h"

extern bool g_ui_busy;

static int tmw_itoa(uint32_t v,char* o){ char t[12]; int ti=0; if(!v)t[ti++]='0'; while(v){t[ti++]='0'+v%10;v/=10;} int j=0; while(ti) o[j++]=t[--ti]; o[j]=0; return j; }
static void tmw_size(uint32_t b,char* o){
    int p=0;
    if(b<1024){ p=tmw_itoa(b,o); o[p++]=' '; o[p++]='B'; }
    else if(b<1024*1024){ p=tmw_itoa(b/1024,o); o[p++]=' '; o[p++]='K'; o[p++]='B'; }
    else { p=tmw_itoa(b/(1024*1024),o); o[p++]='.'; o[p++]='0'+(b/(104858))%10; o[p++]=' '; o[p++]='M'; o[p++]='B'; }
    o[p]=0;
}
static void tmw_cat(char* d,const char* s){ int i=0; while(d[i]) i++; int j=0; while(s[j]&&i<95) d[i++]=s[j++]; d[i]=0; }

struct TimeMachine : public Window {
    int sel;          /* selected restore point (slot) */
    int bdir;         /* browsed directory inside snapshot */
    int bsel;         /* selected node in browser */
    int armed;        /* slot armed for system restore (2-click confirm) */
    uint32_t restart_ms;
    uint32_t last_click_ms; int last_item;
    TimeMachine():Window("Time Machine",110,70,620,400){
        sel=-1; bdir=0; bsel=-1; armed=-1; restart_ms=0; last_click_ms=0; last_item=-2;
    }
    bool TR(){ return g_lang==LANG_TR; }
    static void Txt(int tx,int ty,const char* t){
        uint32_t bg=(tx>=0&&tx<(int)SW&&ty+4>=0&&ty+4<(int)SH)?backbuffer[(ty+4)*SW+tx+2]:0x101828;
        DrawStringAdaptive(tx,ty,t,bg);
    }
    void Btn(int bx,int by,int bw,const char* t,bool en,uint32_t tc){
        DrawGradientV(bx,by,bw,16,en?0xECE9D8:0xEEE8E0,en?0xD4D0C8:0xDDD8D0);
        DrawBevel(bx,by,bw,16,true);
        DrawString(bx+6,by+4,t,en?tc:0x888880);
    }
    void DrawContent() override {
        if(restart_ms){
            g_ui_busy=true;
            DrawRect(x+2,y+26,w-4,h-28,0x0E1626);
            const char* m=TR()?"Geri yukleniyor, yeniden baslatiliyor...":"Restoring, restarting...";
            DrawString(x+w/2-StringWidth(m)/2,y+h/2-4,m,0xE8EEF8);
            if(ui_now_ms()>=restart_ms) acpi_restart();
            return;
        }
        DrawRect(x+2,y+26,w-4,h-28,TP().win_content);
        DrawGradientV(x+2,y+26,w-4,22,0xDDD8CC,0xCCC8BC);
        DrawRect(x+2,y+47,w-4,1,0xA09888);
        if(!tm_used(sel)) sel=-1;
        Btn(x+5,y+29,112,TR()?"Yeni nokta":"New point",g_disk.present,0x006000);
        Btn(x+121,y+29,112,armed==sel&&sel>=0?(TR()?"Emin misin?":"Sure?"):(TR()?"Geri al":"Roll back"),sel>=0,0xCC6000);
        Btn(x+237,y+29,50,TR()?"Sil":"Delete",sel>=0,0xCC0000);
        int rx=x+300;
        Btn(rx,y+29,100,TR()?"Geri getir":"Restore item",sel>=0&&bsel>0,0x006000);
        DrawRect(x+293,y+48,1,h-50,0xC0BCB4);

        /* left list */
        int order[TM_MAX]; int n=tm_sorted(order);
        if(n==0){
            Txt(x+14,y+64,TR()?"Henuz geri yukleme noktasi yok.":"No restore points yet.");
            Txt(x+14,y+80,TR()?"'Nokta olustur' tum dosya":"Press 'Create point' to freeze");
            Txt(x+14,y+94,TR()?"sistemini dondurur.":"the whole file system.");
        }
        for(int r=0;r<n;r++){
            int i=order[r]; TmSnap& s=g_tm[i]; int ry=y+52+r*38;
            if(i==sel) DrawRect(x+3,ry,288,36,LerpColor(TP().win_content,WP_FrameFoc(),30,100));
            DrawDiscAA(x+16,ry+18,7,s.autosnap?0xE0A030:0x4A90E2,255);
            Txt(x+30,ry+4,s.label);
            char l[96]; l[0]=0; char t[12];
            tmw_itoa(s.day,t); tmw_cat(l,t); tmw_cat(l,"/"); tmw_itoa(s.month,t); tmw_cat(l,t); tmw_cat(l,"/"); tmw_itoa(s.year%100,t); tmw_cat(l,t);
            tmw_cat(l," "); if(s.hour<10) tmw_cat(l,"0"); tmw_itoa(s.hour,t); tmw_cat(l,t); tmw_cat(l,":"); if(s.min<10) tmw_cat(l,"0"); tmw_itoa(s.min,t); tmw_cat(l,t);
            tmw_cat(l,"  "); tmw_itoa(s.files,t); tmw_cat(l,t); tmw_cat(l,TR()?" dosya, ":" files, "); tmw_size(s.bytes,t); tmw_cat(l,t);
            Txt(x+30,ry+21,l);
        }

        /* right browser */
        if(sel>=0){
            TmSnap& s=g_tm[sel];
            if(bdir<0||bdir>=CFS_MAX_INODES||!s.nodes[bdir].used) bdir=0;
            char path[96]; path[0]=0; { int chain[12]; int cn=0; int c=bdir; while(c>0&&cn<12){ chain[cn++]=c; c=s.nodes[c].parent; }
                tmw_cat(path,"\\"); for(int k=cn-1;k>=0;k--){ tmw_cat(path,s.nodes[chain[k]].name); if(k) tmw_cat(path,"\\"); } }
            Txt(rx,y+54,path);
            DrawRect(rx,y+68,w-(rx-x)-6,1,0xC0BCB4);
            int ry=y+70; int row=0;
            if(bdir>0){ if(bsel==-2) DrawRect(rx,ry,w-(rx-x)-6,18,LerpColor(TP().win_content,WP_FrameFoc(),30,100));
                Txt(rx+6,ry+5,".."); row=1; }
            int rows=(h-72-8)/18;
            for(int c=0;c<s.nodes[bdir].child_count&&row<rows;c++){
                int ch=s.nodes[bdir].children[c];
                if(ch<=0||ch>=CFS_MAX_INODES||!s.nodes[ch].used) continue;
                if(bdir==0&&s.nodes[ch].name[0]=='$') continue;
                int yy=ry+row*18; row++;
                if(ch==bsel) DrawRect(rx,yy,w-(rx-x)-6,18,LerpColor(TP().win_content,WP_FrameFoc(),30,100));
                bool dir=s.nodes[ch].type==CFS_DIR;
                DrawRect(rx+4,yy+4,12,10,dir?0xE8C040:0xF4F4F4);
                DrawRectBorder(rx+4,yy+4,12,10,dir?0x9A7A10:0x808080);
                Txt(rx+22,yy+5,s.nodes[ch].name);
                if(!dir){ char sz[16]; tmw_size(s.nodes[ch].size,sz); Txt(x+w-80,yy+5,sz); }
            }
            if(row==0||(bdir>0&&row==1)) Txt(rx+6,ry+row*18+5,TR()?"(bos)":"(empty)");
        } else {
            Txt(rx,y+60,TR()?"Bir geri yukleme noktasi sec.":"Select a restore point.");
            Txt(rx,y+76,TR()?"Icindeki dosyalara goz at,":"Browse its files and bring");
            Txt(rx,y+90,TR()?"tek tek geri getir ya da":"single items back, or roll");
            Txt(rx,y+104,TR()?"tum sistemi o ana dondur.":"the whole system back.");
        }
    }
    void OnClickContent(int mx,int my) override {
        if(restart_ms) return;
        int order[TM_MAX]; int n=tm_sorted(order);
        if(my>=y+29&&my<=y+45){
            if(mx>=x+5&&mx<=x+117&&g_disk.present){
                char lab[40]; lab[0]=0; tmw_cat(lab,TR()?"Nokta ":"Restore point "); char t[12]; tmw_itoa(g_tm_seq+1,t); tmw_cat(lab,t);
                int s=tm_create(lab,false);
                if(s>=0){ sel=s; bdir=0; bsel=-1; armed=-1;
                    ToastPush(TR()?"Geri yukleme noktasi olusturuldu":"Restore point created",lab,0x4A90E2); }
                else ToastPush(TR()?"Nokta olusturulamadi":"Could not create point",TR()?"Yer yok ya da disk hatasi.":"Out of space or disk error.",0xD04040);
            } else if(mx>=x+121&&mx<=x+233&&sel>=0){
                if(armed!=sel){ armed=sel; }
                else if(tm_restore_system(sel)){
                    ToastPush(TR()?"Sistem geri aliniyor":"Rolling back",TR()?"Yeniden baslatiliyor...":"Restarting...",0xE0A030);
                    restart_ms=ui_now_ms()+1500; }
            } else if(mx>=x+237&&mx<=x+287&&sel>=0){
                if(tm_delete(sel)){ sel=-1; armed=-1; bsel=-1; bdir=0;
                    ToastPush(TR()?"Nokta silindi":"Restore point deleted",TR()?"Disk alani serbest birakildi.":"Disk space was freed.",0xD04040); }
            } else if(mx>=x+300&&mx<=x+400&&sel>=0&&bsel>0){
                if(tm_restore_node(sel,bsel)) ToastPush(TR()?"Geri getirildi":"Restored",g_tm[sel].nodes[bsel].name,0x2FA84F);
                else ToastPush(TR()?"Geri getirilemedi":"Could not restore",TR()?"Klasor dolu ya da yer yok.":"Folder full or out of space.",0xD04040);
            }
            return;
        }
        if(mx<x+293){
            int r=(my-(y+52))/38;
            if(my>=y+52&&r>=0&&r<n){ int i=order[r]; if(i!=sel){ sel=i; bdir=0; bsel=-1; } if(armed!=sel) armed=-1; }
            return;
        }
        if(sel>=0&&my>=y+70){
            TmSnap& s=g_tm[sel]; int row=(my-(y+70))/18; int cur=0; int hit=-1;
            if(bdir>0){ if(row==0) hit=-2; cur=1; }
            if(hit==-1) for(int c=0;c<s.nodes[bdir].child_count;c++){
                int ch=s.nodes[bdir].children[c];
                if(ch<=0||ch>=CFS_MAX_INODES||!s.nodes[ch].used) continue;
                if(bdir==0&&s.nodes[ch].name[0]=='$') continue;
                if(cur==row){ hit=ch; break; } cur++;
            }
            if(hit==-1){ bsel=-1; return; }
            uint32_t now=ui_now_ms(); bool dbl=(hit==last_item&&now-last_click_ms<500);
            last_item=hit; last_click_ms=now;
            if(hit==-2){ if(dbl||true){ bdir=s.nodes[bdir].parent; if(bdir<0) bdir=0; bsel=-1; } return; }
            bsel=hit;
            if(dbl&&s.nodes[hit].type==CFS_DIR){ bdir=hit; bsel=-1; last_item=-2; }
        }
    }
};
#endif
