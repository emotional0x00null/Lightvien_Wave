/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef RECYCLEBIN_H
#define RECYCLEBIN_H
/*
 * apps/recyclebin.h — Recycle Bin
 * ================================
 * Gerçek çöp kutusu: CandleFS içinde gizli "$Recycle.Bin" klasörü.
 * Silinen öğe, orijinal üst klasörünün düğüm numarasını taşıyan bir
 * "p<idx>" alt klasörüne TAŞINIR (veri kopyalanmaz, kalıcıdır).
 * Restore, öğeyi orijinal klasörüne geri koyar (klasör yoksa Desktop/kök).
 */
#include "../gui.h"
#include "../kernel/vfs.h"
#include "../kernel/vfs_persist.h"
#include "../theme.h"
#include "../bsod.h"
#include "../lang.h"
#include "../toast.h"

bool TmAutoSnapshot(const char* label);   /* shell.cpp */
#define RB_NAME "$Recycle.Bin"
#define RB_MAXI 128

static int rb_root(bool create){
    int r=g_vfs.FindChild(0,RB_NAME);
    if(r<0&&create) r=g_vfs.MkDir(0,RB_NAME);
    return r;
}
static bool rb_in_bin(int idx){
    int bin=rb_root(false); if(bin<0) return false;
    int c=idx;
    for(int d=0;d<32&&c>0&&c<CFS_MAX_INODES;d++){ if(c==bin) return true; c=g_vfs.nodes[c].parent; }
    return false;
}
static void rb_persist(){ if(!g_disk.present||!vfs_save()) BSOD(BSOD_DRIVER_IRQL); }

static void rb_unique(int dir,const char* name,char* out){
    int n=0; while(name[n]&&n<31){out[n]=name[n];n++;} out[n]=0;
    for(int k=2;g_vfs.FindChild(dir,out)>=0&&k<1000;k++){
        int base=0; while(name[base]&&base<24){out[base]=name[base];base++;}
        out[base++]='~';
        char t[6]; int ti=0,v=k; while(v>0){t[ti++]='0'+v%10;v/=10;}
        while(ti>0) out[base++]=t[--ti];
        out[base]=0;
    }
}
/* Öğeyi çöp kutusuna taşı. Zaten kutudaysa kalıcı sil. */
static bool rb_trash(int idx){
    if(idx<=0||idx>=CFS_MAX_INODES||!g_vfs.nodes[idx].used) return false;
    int bin=rb_root(true); if(bin<0) return false;
    if(idx==bin) return false;
    if(rb_in_bin(idx)) return g_vfs.RemoveNode(idx);
    int par=g_vfs.nodes[idx].parent;
    char bn[12]; bn[0]='p'; { char t[8]; int ti=0,v=par; if(v==0)t[ti++]='0'; while(v>0){t[ti++]='0'+v%10;v/=10;}
        int j=1; while(ti>0) bn[j++]=t[--ti]; bn[j]=0; }
    int bucket=g_vfs.FindChild(bin,bn);
    if(bucket<0) bucket=g_vfs.MkDir(bin,bn);
    if(bucket<0) return false;
    char nm[32]; rb_unique(bucket,g_vfs.nodes[idx].name,nm);
    return g_vfs.RenameNode(idx,bucket,nm);
}
static void rb_cleanup_bucket(int bucket){
    if(bucket>0&&g_vfs.nodes[bucket].used&&g_vfs.nodes[bucket].child_count==0) g_vfs.RemoveNode(bucket);
}
/* Kutudaki tüm öğeleri listele (düğüm numaraları) */
static int rb_list(int* out,int maxn){
    int bin=rb_root(false), n=0; if(bin<0) return 0;
    VfsNode& b=g_vfs.nodes[bin];
    for(int i=0;i<b.child_count;i++){
        int bk=b.children[i]; if(bk<0||!g_vfs.nodes[bk].used) continue;
        VfsNode& k=g_vfs.nodes[bk];
        for(int j=0;j<k.child_count&&n<maxn;j++){
            int c=k.children[j]; if(c>=0&&g_vfs.nodes[c].used) out[n++]=c;
        }
    }
    return n;
}
static int  rb_count(){ int tmp[RB_MAXI]; return rb_list(tmp,RB_MAXI); }
static bool rb_restore(int item){
    if(item<=0||!g_vfs.nodes[item].used||!rb_in_bin(item)) return false;
    int bucket=g_vfs.nodes[item].parent;
    int dest=0; const char* bn=g_vfs.nodes[bucket].name;
    if(bn[0]=='p'){ int v=0; for(int i=1;bn[i];i++) v=v*10+(bn[i]-'0'); dest=v; }
    if(dest<0||dest>=CFS_MAX_INODES||!g_vfs.nodes[dest].used||g_vfs.nodes[dest].type!=CFS_DIR||rb_in_bin(dest)) {
        int u=g_vfs.FindChild(0,"Users"); int d2=-1;
        if(u>=0&&g_vfs.nodes[u].child_count>0){ int first=g_vfs.nodes[u].children[0]; if(first>=0) d2=g_vfs.FindChild(first,"Desktop"); }
        dest=(d2>=0)?d2:0;
    }
    char nm[32]; rb_unique(dest,g_vfs.nodes[item].name,nm);
    bool ok=g_vfs.RenameNode(item,dest,nm);
    if(ok) rb_cleanup_bucket(bucket);
    return ok;
}
static bool rb_purge(int item){
    if(item<=0||!g_vfs.nodes[item].used||!rb_in_bin(item)) return false;
    int bucket=g_vfs.nodes[item].parent;
    bool ok=g_vfs.RemoveNode(item);
    if(ok) rb_cleanup_bucket(bucket);
    return ok;
}
static void rb_empty(){
    int tmp[RB_MAXI]; int n;
    while((n=rb_list(tmp,RB_MAXI))>0){
        bool any=false;
        for(int i=0;i<n;i++) if(rb_purge(tmp[i])) any=true;
        if(!any) break;
    }
}

struct RecycleBin : public Window {
    int sel;   /* seçili düğüm, -1 yok */
    int scroll;
    RecycleBin():Window("Recycle Bin",140,90,420,300){ sel=-1; scroll=0; }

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
        DrawRect(x+2,y+26,w-4,h-28,TP().win_content);
        DrawGradientV(x+2,y+26,w-4,22,0xDDD8CC,0xCCC8BC);
        DrawRect(x+2,y+47,w-4,1,0xA09888);
        int items[RB_MAXI]; int n=rb_list(items,RB_MAXI);
        bool has=(sel>=0&&g_vfs.nodes[sel].used&&rb_in_bin(sel));
        if(!has) sel=-1;
        Btn(x+5,y+29,70,"Restore",sel>=0,0x006000);
        Btn(x+79,y+29,64,"Delete",sel>=0,0xCC0000);
        Btn(x+147,y+29,88,"Empty Bin",n>0,0xCC0000);

        int ly=y+50;
        DrawGradientV(x+2,ly,w-4,16,LerpColor(TP().win_content,WP_FrameFoc(),15,100),TP().win_content);
        Txt(x+8,ly+4,"Name");
        Txt(x+190,ly+4,"Type");
        Txt(x+270,ly+4,"Size");
        DrawRect(x+2,ly+16,w-4,1,0xC0BCB4);
        int rows=(h-(ly-y)-16-22)/18; if(rows<1) rows=1;
        if(scroll>n-rows) scroll=n-rows; if(scroll<0) scroll=0;
        if(n==0){
            Txt(x+w/2-80,y+h/2-6,"Recycle Bin is empty");
        }
        for(int r=0;r<rows&&scroll+r<n;r++){
            int c=items[scroll+r]; VfsNode& nd=g_vfs.nodes[c];
            int ry=ly+18+r*18;
            if(c==sel) DrawRect(x+2,ry,w-4,18,LerpColor(TP().win_content,WP_FrameFoc(),30,100));
            bool dir=(nd.type==CFS_DIR);
            DrawRect(x+8,ry+4,12,10,dir?0xE8C040:0xF4F4F4);
            DrawRectBorder(x+8,ry+4,12,10,dir?0x9A7A10:0x808080);
            Txt(x+26,ry+5,nd.name);
            Txt(x+190,ry+5,dir?"Folder":"File");
            if(!dir){
                char sz[16]; int v=(int)nd.size,ti=0; char t[12];
                if(v==0)t[ti++]='0'; while(v>0){t[ti++]='0'+v%10;v/=10;}
                int j=0; while(ti>0) sz[j++]=t[--ti]; sz[j++]=' '; sz[j++]='B'; sz[j]=0;
                Txt(x+270,ry+5,sz);
            }
        }
        DrawRect(x+2,y+h-20,w-4,1,0xC0BCB4);
        char st[32]; int v=n,ti=0; char t[12]; if(v==0)t[ti++]='0'; while(v>0){t[ti++]='0'+v%10;v/=10;}
        int j=0; while(ti>0) st[j++]=t[--ti]; const char* tail=(n==1)?" item":" items"; for(int k=0;tail[k];k++) st[j++]=tail[k]; st[j]=0;
        Txt(x+8,y+h-15,st);
    }
    void OnClickContent(int mx,int my) override {
        int items[RB_MAXI]; int n=rb_list(items,RB_MAXI);
        if(my>=y+29&&my<=y+45){
            if(mx>=x+5&&mx<=x+75&&sel>=0){ if(rb_restore(sel)){sel=-1;rb_persist();ToastPush(g_lang==LANG_TR?"Geri yuklendi":"Restored",g_lang==LANG_TR?"Oge asil konumuna geri alindi.":"Item moved back to its folder.",0x2FA84F);} }
            else if(mx>=x+79&&mx<=x+143&&sel>=0){ if(TmAutoSnapshot(g_lang==LANG_TR?"Otomatik: kalici silmeden once":"Auto: before permanent delete"),rb_purge(sel)){sel=-1;rb_persist();ToastPush(g_lang==LANG_TR?"Kalici silindi":"Deleted permanently",g_lang==LANG_TR?"Oge geri alinamaz sekilde silindi.":"The item cannot be recovered.",0xD04040);} }
            else if(mx>=x+147&&mx<=x+235&&n>0){ TmAutoSnapshot(g_lang==LANG_TR?"Otomatik: cop bosaltmadan once":"Auto: before emptying bin"); rb_empty(); sel=-1; rb_persist(); ToastPush(g_lang==LANG_TR?"Cop kutusu bosaltildi":"Recycle Bin emptied",g_lang==LANG_TR?"Tum ogeler kalici olarak silindi.":"All items were deleted permanently.",0xE0A030); }
            return;
        }
        int ly=y+50;
        if(my>=ly+18){
            int r=(my-(ly+18))/18, i=scroll+r;
            sel=(i>=0&&i<n)?items[i]:-1;
        }
    }
};
#endif
