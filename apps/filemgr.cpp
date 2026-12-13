/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "filemgr.h"
#include "../lang.h"
#include "../theme.h"
#include "../kernel/vfs_persist.h"
#include "../bsod.h"
#include "recyclebin.h"
#include "mediaplayer.h"

static void fm_persist_changes(){
    if(!g_disk.present||!vfs_save())BSOD(BSOD_DRIVER_IRQL);
}

static void fs_strcpy(char* d, const char* s, int n=31){
    int i=0; while(s[i]&&i<n){d[i]=s[i];i++;} d[i]=0;
}
static int fs_strlen(const char* s){ int i=0; while(s[i])i++; return i; }
static void fs_int2str(int v, char* buf){
    if(v==0){buf[0]='0';buf[1]=0;return;}
    char t[12]; int i=0;
    while(v>0){t[i++]='0'+v%10;v/=10;}
    int j=0; for(int k=i-1;k>=0;k--)buf[j++]=t[k]; buf[j]=0;
}

/* 123456789 -> "117.7 MB" */
static void fm_fmt_size(uint64_t b,char* out){
    uint64_t unit=1; const char* u="B";
    if(b>=(1ull<<30)){unit=1ull<<30;u="GB";}
    else if(b>=(1ull<<20)){unit=1ull<<20;u="MB";}
    else if(b>=(1ull<<10)){unit=1ull<<10;u="KB";}
    uint64_t whole=b/unit, tenth=(unit>1)?((b%unit)*10/unit):0;
    char t[24]; fs_int2str((int)whole,t);
    int p=0; for(int i=0;t[i];i++) out[p++]=t[i];
    if(unit>=(1ull<<20)){ out[p++]='.'; out[p++]='0'+(int)tenth; }
    out[p++]=' '; for(int i=0;u[i];i++) out[p++]=u[i]; out[p]=0;
}
static void fm_cat(char* d,const char* s2){ int n=fs_strlen(d); int i=0; while(s2[i]&&n<126) d[n++]=s2[i++]; d[n]=0; }

/* ── Drives view ("This PC"): real figures from the CandleFS bitmap and ATA ── */
struct FmDriveInfo{
    uint64_t vol_total, vol_free;   /* CandleFS volume, bytes */
    bool     disk; bool cfs_ok;
    uint64_t disk_total, part_total;
    char     model[41];
};
static void fm_drive_info(FmDriveInfo& d){
    uint32_t free_blocks=0;
    for(uint32_t b=0;b<(uint32_t)CFS_TOTAL_BLOCKS;b++) if(!g_vfs.BlockUsed(b)) free_blocks++;
    d.vol_total=(uint64_t)CFS_TOTAL_BLOCKS*CFS_BLOCK_SIZE;
    d.vol_free=(uint64_t)free_blocks*CFS_BLOCK_SIZE;
    d.disk=g_disk.present; d.cfs_ok=false; d.disk_total=0; d.part_total=0; d.model[0]=0;
    if(d.disk){
        CfsSuperblock sb; d.cfs_ok=cfs_probe_superblock(sb);   /* is this really the Lightvien disk? */
        d.disk_total=(uint64_t)g_disk.sectors*512;
        d.part_total=(uint64_t)g_disk.volume_sectors*512;
        fs_strcpy(d.model,g_disk.model,40);
    }
}
static void fm_draw_disk_icon(int ix,int iy,bool hdd_led_on){
    DrawSoftShadow(ix+3,iy+26,38,6,0,2,4,60);
    RoundRectFillA(ix,iy+8,44,22,5,0x8C97A6,255);          /* body */
    RoundRectFillA(ix,iy+8,44,9,5,0xB4BEC9,255);           /* top face */
    RoundRectBorderA(ix,iy+8,44,22,5,0x5E6877,200);
    RoundRectFillA(ix+5,iy+21,24,3,1,0x4A5360,200);        /* slot */
    DrawDiscAA(ix+36,iy+23,2,hdd_led_on?0x4CD964:0x707880,255); /* LED */
}
static void fm_draw_bar(int bx,int by,int bw,uint64_t used,uint64_t total){
    RoundRectFillA(bx,by,bw,12,5,0xDADDE2,255);
    RoundRectBorderA(bx,by,bw,12,5,0xA0A8B4,255);
    if(total==0) return;
    int fw=(int)((uint64_t)(bw-2)*used/total); if(used>0&&fw<8) fw=8; if(fw>bw-2) fw=bw-2;
    bool hot=(used*100/total)>=90;
    if(fw>0) RoundRectFillA(bx+1,by+1,fw,10,4,hot?0xD04040:0x3A7BD5,255);
}

FileMgr::FileMgr() : Window("", 60, 40, 460, 340) {
    cwd = 0; selected = -1; scroll = 0;
    rename_mode = false; rename_cursor = 0;
    rename_buf[0] = 0; open_request_node = -1;
    audio_pick_mode = false; audio_open_request_node = -1;
    in_cd=false; cd_inited=false; cd_last_poll=0; cd_gen=0; iso_n=0; iso_sel=-1; iso_scroll=0; iso_depth=0; iso_path[0]=0;
    SetTitle(LS(S_FILES_TITLE));
}

void FileMgr::BuildPath(int idx, char* buf, int buf_size) {
    if(buf_size <= 0) return;
    if(idx < 0 || idx >= VFS_MAX_NODES || !g_vfs.nodes[idx].used) {
        buf[0]=0;
        return;
    }
    /* A:\ is the File Manager's drive alias for CandleFS in lightos.img. */
    int chain[16]; int depth=0;
    int cur = idx;
    while(cur > 0 && cur < VFS_MAX_NODES && depth < 16) {
        chain[depth++]=cur;
        cur=g_vfs.nodes[cur].parent;
    }
    int pos=0;
    const char* root="A:\\";
    while(root[pos] && pos<buf_size-1) { buf[pos]=root[pos]; pos++; }
    for(int i=depth-1;i>=0;i--){
        const char* n = g_vfs.nodes[chain[i]].name;
        int j=0;
        while(n[j]&&pos<buf_size-1){buf[pos++]=n[j++];}
        if(i>0&&pos<buf_size-1) buf[pos++]='\\';
    }
    buf[pos]=0;
}

int FileMgr::GetChild(int nth) {
    if(cwd<0) return -1;
    VfsNode& d = g_vfs.nodes[cwd];
    int count=0;
    for(int i=0;i<d.child_count;i++){
        int ci = d.children[i];
        if(ci<0||!g_vfs.nodes[ci].used) continue;
        if(count == nth) return ci;
        count++;
    }
    return -1;
}

int visibleChildren(int cwd){
    if(cwd<0) return 0;
    VfsNode& d=g_vfs.nodes[cwd];
    int cnt=0;
    for(int i=0;i<d.child_count;i++) if(d.children[i]>=0&&g_vfs.nodes[d.children[i]].used) cnt++;
    return cnt;
}

void FileMgr::DrawFileIcon(int fx, int fy, bool is_dir, bool sel, bool hov){
    uint32_t hlcol = sel ? 0x0054E3 : (hov ? 0x80B0E0 : 0xFFFFFF);
    if(sel||hov) DrawRect(fx-2,fy-2,44,52,sel?0xCCDDFF:0xEEF4FF);
    if(is_dir){
        DrawGradientV(fx, fy+5, 40, 28, 0xFFCC00, 0xCCA000);
        DrawGradientV(fx, fy+1, 16, 6,  0xFFDD44, 0xFFCC00);
        DrawRectBorder(fx,fy+5,40,28,0xAA7700);
        DrawRect(fx+3,fy+11,34,2,0xFFE566);
    } else {
        DrawGradientV(fx, fy, 34, 42, 0xFFFFFF, 0xF0F0EC);
        DrawRect(fx+22,fy,12,12,0xD4D0C8);
        DrawRect(fx+22,fy,1,12,0x909090);
        DrawRect(fx+22,fy+12,12,1,0x909090);
        DrawRectBorder(fx,fy,34,42,0xA8A4A0);
        DrawRect(fx+4,fy+15,22,1,0xC8C4C0);
        DrawRect(fx+4,fy+21,22,1,0xC8C4C0);
        DrawRect(fx+4,fy+27,16,1,0xC8C4C0);
    }
    if(sel) DrawRectBorder(fx-2,fy-2,44,52,0x0054E3);
    (void)hov; (void)hlcol;
}

void FileMgr::DrawBreadcrumb(){
    /* Adres çubuğu */
    DrawGradientV(x+2,y+26,w-4,20,0xECE9D8,0xD8D4C8);
    DrawRect(x+2,y+45,w-4,1,0xA09888);

    /* Geri butonu */
    bool canBack = (cwd==0 || (cwd>0 && g_vfs.nodes[cwd].parent >= 0));
    DrawGradientV(x+4,y+28,28,16,
        canBack?0xD0CCB8:0xC8C4B0, canBack?0xB8B4A0:0xB0ACA0);
    DrawBevel(x+4,y+28,28,16,true);
    DrawString(x+10,y+32,"<-",canBack?0x000000:0x888880);

    /* Yol */
    char pathbuf[128];
    if(in_cd){ fs_strcpy(pathbuf,"This PC > CD/DVD Drive (D:)",127); if(iso_path[0]){ int n=0; while(pathbuf[n]) n++; const char* q=iso_path; while(*q&&n<126) pathbuf[n++]=*q++; pathbuf[n]=0; } }
    else if(cwd<0) fs_strcpy(pathbuf,"This PC",127); else BuildPath(cwd, pathbuf, 128);
    DrawRect(x+36,y+29,w-72,14,0xFFFFFF);
    DrawRectBorder(x+36,y+29,w-72,14,0x888880);
    DrawString(x+40,y+31,pathbuf,0x000080);
}

void FileMgr::DrawToolbar(){
    DrawGradientV(x+2,y+46,w-4,22,0xDDD8CC,0xCCC8BC);
    DrawRect(x+2,y+67,w-4,1,0xA09888);

    /* Yeni Klasör */
    DrawGradientV(x+5,y+49,70,16,0xECE9D8,0xD4D0C8);
    DrawBevel(x+5,y+49,70,16,true);
    DrawString(x+8,y+53,"+ Folder",0x000000);

    /* Yeni Dosya */
    DrawGradientV(x+79,y+49,62,16,0xECE9D8,0xD4D0C8);
    DrawBevel(x+79,y+49,62,16,true);
    DrawString(x+82,y+53,"+ File",0x000000);

    /* Sil */
    int di = x+145;
    DrawGradientV(di,y+49,44,16,selected>=0?0xFFDDDD:0xEEE8E0,selected>=0?0xFFB8B8:0xDDD8D0);
    DrawBevel(di,y+49,44,16,true);
    DrawString(di+4,y+53,"Delete",selected>=0?0xCC0000:0x888880);

    if(audio_pick_mode){
        DrawGradientV(x+194,y+49,50,16,0xD8E8FF,0xAFC8E8);
        DrawBevel(x+194,y+49,50,16,true);
        DrawString(x+199,y+53,"Open",0x102040);
    }
}

void FileMgr::DrawSidebar(){
    DrawGradientV(x+2,y+68,90,h-90,0xDDD8CC,0xCCC8BC);
    DrawRect(x+91,y+68,1,h-90,0xA09888);
    DrawString(x+6,y+74,"Drives",0x504840);
    DrawRect(x+4,y+85,1,h-105,0x908878);

    /* This PC (drives overview) */
    bool pSel=(cwd<0);
    DrawGradientV(x+6,y+90,78,18,pSel?TP().title_foc_top:0xECE9D8,pSel?TP().title_foc_bot:0xD4D0C8);
    if(pSel) DrawRectBorder(x+6,y+90,78,18,TP().win_frame_foc);
    DrawString(x+10,y+95,"This PC",pSel?TP().title_foc_text:0x000000);

    /* CandleFS volume stored inside lightos.img. */
    bool cSel = (cwd==0||(cwd>0&&g_vfs.nodes[cwd].parent==0));
    DrawGradientV(x+6,y+112,78,18,cSel?TP().title_foc_top:0xECE9D8,cSel?TP().title_foc_bot:0xD4D0C8);
    if(cSel) DrawRectBorder(x+6,y+112,78,18,TP().win_frame_foc);
    DrawString(x+10,y+117,"A: Lightvien",cSel?TP().title_foc_text:0x000000);

    DrawString(x+10,y+137,"Saved to disk",0x606858);
}

void FileMgr::DrawDrives(){
    int lx=x+95, ly=y+70, lw=w-97, lh=h-92;
    DrawRect(lx,ly,lw,lh,0xFFFFFF);
    DrawRectBorder(lx,ly,lw,lh,0xC0BCB8);
    DrawGradientV(lx+1,ly+1,lw-2,16,0xECE9D8,0xD4D0C8);
    DrawRect(lx+1,ly+16,lw-2,1,0xA09888);
    DrawString(lx+4,ly+5,"Devices and drives",0x404040);

    FmDriveInfo d; fm_drive_info(d);
    PollCd();
    for(int c=0;c<3;c++){
        int cy=ly+24+c*76;
        if(cy+68>ly+lh) break;
        bool sel=(selected==c);
        if(sel){ RoundRectFillA(lx+6,cy,lw-12,68,8,0x3A7BD5,40); RoundRectBorderA(lx+6,cy,lw-12,68,8,0x3A7BD5,170); }
        fm_draw_disk_icon(lx+14,cy+14,d.disk);
        int tx=lx+68, bw=lw-12-70-8; char a[24],b2[24],line[128];
        if(c==0){
            DrawString(tx,cy+8,d.disk?"Lightvien (A:)":"Lightvien (A:) - RAM only",0x101820);
            fm_draw_bar(tx,cy+24,bw,d.vol_total-d.vol_free,d.vol_total);
            fm_fmt_size(d.vol_free,a); fm_fmt_size(d.vol_total,b2);
            line[0]=0; fm_cat(line,a); fm_cat(line," free of "); fm_cat(line,b2);
            DrawString(tx,cy+41,line,0x404850);
            DrawString(tx,cy+54,d.disk?(d.cfs_ok?"CandleFS - Lightvien disk found":"CandleFS - formatted on next save"):"No disk found - changes are not saved",0x707880);
        }else if(c==2){
            fm_draw_disk_icon(lx+14,cy+14,false);
            line[0]=0; fm_cat(line,"CD/DVD Drive (D:)");
            if(g_cd.present&&g_iso.mounted&&g_iso.label[0]){ fm_cat(line," - "); fm_cat(line,g_iso.label); }
            DrawString(tx,cy+8,line,0x101820);
            if(!g_cd.present){ fm_draw_bar(tx,cy+24,bw,0,1); DrawString(tx,cy+41,"No CD/DVD drive detected",0x905020); }
            else if(!g_cd.media){ fm_draw_bar(tx,cy+24,bw,0,1); DrawString(tx,cy+41,"No disc inserted",0x404850); DrawString(tx,cy+54,g_cd.model,0x707880); }
            else{
                fm_draw_bar(tx,cy+24,bw,0,1);
                fm_fmt_size((uint32_t)((uint64_t)g_cd.sectors*2048>0xFFFFFFFFull?0xFFFFFFFFu:g_cd.sectors*2048),a);
                line[0]=0; fm_cat(line,a); fm_cat(line,g_iso.mounted?" disc (ISO 9660)":" disc (unknown file system)");
                DrawString(tx,cy+41,line,0x404850);
                DrawString(tx,cy+54,g_iso.mounted?"Click again to open":"Cannot read this disc format",0x707880);
            }
        }else{
            line[0]=0; fm_cat(line,"Disk 0");
            if(d.disk&&d.model[0]){ fm_cat(line,": "); fm_cat(line,d.model); }
            DrawString(tx,cy+8,d.disk?line:"Disk 0: not detected",0x101820);
            if(d.disk){
                fm_draw_bar(tx,cy+24,bw,d.part_total,d.disk_total);
                fm_fmt_size(d.disk_total,a); fm_fmt_size(d.part_total,b2);
                line[0]=0; fm_cat(line,a); fm_cat(line," total, volume "); fm_cat(line,b2);
                DrawString(tx,cy+41,line,0x404850);
                DrawString(tx,cy+54,"Physical ATA drive",0x707880);
            }else{
                fm_draw_bar(tx,cy+24,bw,0,1);
                DrawString(tx,cy+41,"No ATA drive detected",0x905020);
            }
        }
    }
}

void FileMgr::DrawFileList(){
    if(in_cd){ DrawIso(); return; }
    if(cwd<0){ DrawDrives(); return; }
    int lx=x+95, ly=y+70, lw=w-97, lh=h-92;
    DrawRect(lx,ly,lw,lh,0xFFFFFF);
    DrawRectBorder(lx,ly,lw,lh,0xC0BCB8);

    /* Sütun başlıkları */
    DrawGradientV(lx+1,ly+1,lw-2,16,0xECE9D8,0xD4D0C8);
    DrawRect(lx+1,ly+16,lw-2,1,0xA09888);
    DrawString(lx+4,ly+5,"Name",0x404040);
    DrawString(lx+lw-80,ly+5,"Size",0x404040);
    DrawString(lx+lw-40,ly+5,"Type",0x404040);

    /* Dosya listesi */
    VfsNode& dir = g_vfs.nodes[cwd];
    int iy = ly+18;
    int row = 0;
    int rendered = 0;

    for(int i=0;i<dir.child_count;i++){
        int ci=dir.children[i];
        if(ci<0||!g_vfs.nodes[ci].used) continue;
        /* Sistem dosyalarını gizle */
        const char* nm2=g_vfs.nodes[ci].name;
        extern bool g_dev_mode;
        if(!g_dev_mode){
            bool hidden=false;
            const char* hidelist[]={"System","kernel.bin","boot.cfg","$Recycle.Bin",0};
            for(int hi=0;hidelist[hi];hi++){
                const char* h=hidelist[hi]; int hj=0;
                while(h[hj]&&nm2[hj]&&h[hj]==nm2[hj]) hj++;
                if(!h[hj]&&!nm2[hj]){hidden=true;break;}
            }
            if(hidden) continue;
        }
        if(row < scroll) { row++; continue; }
        if(iy+18 > ly+lh) break;

        VfsNode& node = g_vfs.nodes[ci];
        bool sel = (selected == i);
        bool is_dir = (node.type == VFS_DIR);

        /* Seçili / hover arka plan */
        if(sel) DrawGradientV(lx+1,iy,lw-2,17,0x3060B0,0x2050A0);
        else if(row%2==0) DrawRect(lx+1,iy,lw-2,17,0xF5F5F0);
        else DrawRect(lx+1,iy,lw-2,17,0xFFFFFF);

        /* Mini ikon */
        uint32_t icCol = is_dir ? 0xFFCC00 : 0xFFFFFF;
        DrawRect(lx+4,iy+3,12,12,icCol);
        if(is_dir) DrawRect(lx+4,iy+1,6,3,icCol);
        DrawRectBorder(lx+4,iy+3,12,12,is_dir?0xAA7700:0xA0A0A0);

        /* Adı (rename modunda seçili olanı farklı) */
        if(rename_mode && sel){
            DrawRect(lx+20,iy+2,lw-100,13,0xFFFFFF);
            DrawRectBorder(lx+20,iy+2,lw-100,13,0x0054E3);
            DrawString(lx+22,iy+4,rename_buf,0x000000);
            /* İmleç */
            int cpos = lx+22+rename_cursor*9;
            DrawRect(cpos,iy+3,2,10,0x0054E3);
        } else {
            DrawString(lx+20,iy+5,node.name, sel?0xFFFFFF:0x000000);
        }

        /* Boyut */
        if(!is_dir){
            char szb[16]; fs_int2str(node.size,szb);
            int sl=fs_strlen(szb);
            /* "B" ekle */
            szb[sl]='B'; szb[sl+1]=0;
            DrawString(lx+lw-80,iy+5,szb,sel?0xDDDDDD:0x505050);
        } else {
            DrawString(lx+lw-80,iy+5,"--",sel?0xDDDDDD:0x808080);
        }

        /* Tür */
        DrawString(lx+lw-40,iy+5,is_dir?"DIR":"File",sel?0xCCCCCC:0x808080);

        iy+=17; row++; rendered++;
    }
    if(rendered==0){
        DrawString(lx+18,ly+34,"This folder is empty",0x707070);
        DrawString(lx+18,ly+51,"Use + Folder or + File to add items.",0x909090);
    }
}

void FileMgr::DrawStatusBar(){
    DrawGradientV(x+2,y+h-20,w-4,18,0xDDD8CC,0xCCC8BC);
    DrawRect(x+2,y+h-21,w-4,1,0xA09888);
    char buf[128];
    if(cwd<0){ DrawString(x+6,y+h-15,in_cd?"CD/DVD":"3 drives",0x404840); return; }
    int cnt = visibleChildren(cwd);
    buf[0]='0'+cnt/10; buf[1]='0'+cnt%10; buf[2]=' ';
    const char* it=" items";
    int j=3; int k=0; while(it[k]) buf[j++]=it[k++];
    /* Show the selected entry's full path within the image volume. */
    if(selected>=0){
        int ci=GetChild(selected);
        if(ci>=0){
            buf[j++]=' '; buf[j++]='-'; buf[j++]=' ';
            char full_path[96];
            BuildPath(ci,full_path,sizeof(full_path));
            int max_chars=(w-74)/8;
            int m=0;
            while(full_path[m]&&j<sizeof(buf)-1&&j<max_chars) buf[j++]=full_path[m++];
            if(full_path[m]&&j>=3) {
                buf[j-3]='.'; buf[j-2]='.'; buf[j-1]='.';
            }
        }
    }
    buf[j]=0;
    DrawString(x+6,y+h-15,buf,0x404840);

    /* Bellek göstergesi */
    extern uint32_t ram_total_kb;
    char mb_buf[20];
    uint32_t mb = ram_total_kb/1024;
    fs_int2str((int)mb, mb_buf);
    int ml=fs_strlen(mb_buf);
    mb_buf[ml]='M'; mb_buf[ml+1]='B'; mb_buf[ml+2]=0;
    DrawString(x+w-60,y+h-15,mb_buf,0x606858);
}

void FileMgr::DrawContent(){
    DrawBreadcrumb();
    DrawToolbar();
    DrawSidebar();
    DrawFileList();
    DrawStatusBar();
}

bool FileMgr::PollCd(){
    uint32_t now=ui_now_ms();
    if(cd_inited && now-cd_last_poll<1500) return false;
    cd_last_poll=now;
    if(!cd_inited){ cd_inited=true; g_cd.init(); g_iso.unmount(); if(g_cd.media) g_iso.mount(); return true; }
    bool ch=g_cd.poll();
    if(g_cd.media && (!g_iso.mounted || g_iso.gen!=g_cd.media_gen)){ g_iso.mount(); if(in_cd){ in_cd=false; } ch=true; }
    if(!g_cd.media && g_iso.mounted){ g_iso.unmount(); in_cd=false; ch=true; }
    return ch;
}
void FileMgr::CdLoad(uint32_t ext,uint32_t size){ iso_n=g_iso.list(ext,size,iso_list,160); iso_sel=-1; iso_scroll=0; }
void FileMgr::CdEnter(){ in_cd=true; iso_depth=0; iso_path[0]=0; iso_st_ext[0]=g_iso.root_extent; iso_st_size[0]=g_iso.root_size; iso_depth=1; CdLoad(g_iso.root_extent,g_iso.root_size); }
void FileMgr::CdUp(){
    if(iso_depth<=1){ in_cd=false; cwd=-1; selected=-1; return; }
    iso_depth--; int n=0,last=0; while(iso_path[n]){ if(iso_path[n]=='/') last=n; n++; } iso_path[last]=0;
    CdLoad(iso_st_ext[iso_depth-1],iso_st_size[iso_depth-1]);
}
void FileMgr::DrawIso(){
    int lx=x+95, ly=y+70, lw=w-97, lh=h-92;
    DrawRect(lx,ly,lw,lh,0xFFFFFF); DrawRectBorder(lx,ly,lw,lh,0xC0BCB8);
    DrawGradientV(lx+1,ly+1,lw-2,16,0xECE9D8,0xD4D0C8); DrawRect(lx+1,ly+16,lw-2,1,0xA09888);
    DrawString(lx+4,ly+5,"Name",0x404040); DrawString(lx+lw-70,ly+5,"Size",0x404040);
    int iy=ly+18;
    for(int i=iso_scroll;i<iso_n;i++){
        if(iy+17>ly+lh) break;
        IsoEntry& e=iso_list[i];
        if(i==iso_sel) DrawRect(lx+2,iy,lw-4,17,0xCCE0FF);
        bool media=!e.dir&&MediaPlayer::IsMediaName(e.name);
        DrawString(lx+8,iy+4,e.dir?"[+]":(media?"(>)":"   "),e.dir?0xC09010:0x3070C0);
        DrawString(lx+34,iy+4,e.name,0x101820);
        if(!e.dir){ char b[24]; fm_fmt_size(e.size,b); DrawString(lx+lw-70,iy+4,b,0x505860); }
        iy+=17;
    }
    if(iso_n==0) DrawString(lx+10,ly+30,"(empty)",0x808890);
}

void FileMgr::DoBack(){
    if(in_cd){ CdUp(); return; }
    if(cwd==0){ cwd=-1; selected=-1; scroll=0; return; }
    if(cwd>=0 && g_vfs.nodes[cwd].parent>=0){
        cwd = g_vfs.nodes[cwd].parent;
        selected=-1; scroll=0;
    }
}

void FileMgr::DoNewFolder(){
    if(cwd<0) return;
    int idx = g_vfs.MkDir(cwd, "New Folder");
    if(idx>=0)fm_persist_changes();
}

void FileMgr::DoNewFile(){
    if(cwd<0) return;
    int idx = g_vfs.MkFile(cwd, "new_file.txt","");
    if(idx>=0)fm_persist_changes();
}

void FileMgr::DoDelete(){
    if(selected<0) return;
    int ci=GetChild(selected);
    if(ci<0) return;
    /* Gerçek çöp kutusu: silinen öğe $Recycle.Bin'e taşınır */
    char tn[32]; fs_strcpy(tn,g_vfs.nodes[ci].name);
    if(rb_trash(ci)){
        selected=-1;
        fm_persist_changes();
        ToastPush(g_lang==LANG_TR?"Cop kutusuna tasindi":"Moved to Recycle Bin",tn,0x4A90E2);
    }
}

void FileMgr::OnClickContent(int mx, int my){
    /* Geri butonu */
    if(mx>=x+4&&mx<=x+32&&my>=y+29&&my<=y+44){ DoBack(); return; }

    /* Toolbar */
    if(my>=y+49&&my<=y+64){
        if(mx>=x+5&&mx<=x+74)   { DoNewFolder(); return; }
        if(mx>=x+79&&mx<=x+140) { DoNewFile();   return; }
        if(mx>=x+145&&mx<=x+188){ DoDelete();    return; }
        if(audio_pick_mode&&mx>=x+194&&mx<=x+244){
            int ci=GetChild(selected);
            if(ci>=0&&g_vfs.nodes[ci].type==VFS_FILE)
                audio_open_request_node=ci;
            return;
        }
    }

    /* Sidebar */
    if(mx>=x+6&&mx<=x+84&&my>=y+90&&my<=y+107){ in_cd=false;cwd=-1;selected=-1;scroll=0; return; }
    if(mx>=x+6&&mx<=x+84&&my>=y+112&&my<=y+129){ in_cd=false;cwd=0;selected=-1;scroll=0; return; }

    /* Drives view: card click selects, second click opens A: */
    if(cwd<0&&!in_cd){
        int lx2=x+95, ly2=y+70, lw2=w-97;
        if(mx>=lx2+6&&mx<=lx2+lw2-6){
            for(int c=0;c<3;c++){
                int cy=ly2+24+c*76;
                if(my>=cy&&my<=cy+68){
                    if(selected==c){ if(c==0){ cwd=0; selected=-1; scroll=0; } else if(c==2&&g_cd.media&&g_iso.mounted) CdEnter(); }
                    else selected=c;
                    return;
                }
            }
        }
        selected=-1; return;
    }

    if(in_cd){
        int ilx=x+95, ily=y+70, ilw=w-97;
        if(mx<ilx||mx>ilx+ilw||my<ily+18) return;
        int idx=(my-(ily+18))/17+iso_scroll;
        if(idx<0||idx>=iso_n){ iso_sel=-1; return; }
        if(iso_sel!=idx){ iso_sel=idx; return; }
        IsoEntry& e=iso_list[idx];
        if(e.dir){ if(iso_depth<15){ iso_st_ext[iso_depth]=e.extent; iso_st_size[iso_depth]=e.size; iso_depth++; int n=0; while(iso_path[n]) n++; if(n<90){ iso_path[n++]='/'; for(int i=0;e.name[i]&&n<94;i++) iso_path[n++]=e.name[i]; iso_path[n]=0; } CdLoad(e.extent,e.size); } }
        else if(MediaPlayer::IsMediaName(e.name)){
            g_media_req.pending=true; g_media_req.kind=2; g_media_req.node=-1; g_media_req.extent=e.extent; g_media_req.size=e.size;
            int i=0; while(e.name[i]&&i<63){ g_media_req.name[i]=e.name[i]; i++; } g_media_req.name[i]=0;
        }
        return;
    }

    /* Dosya listesi */
    int lx=x+95,ly=y+70,lw=w-97;
    if(mx<lx||mx>lx+lw||my<ly+18) return;

    int row=(my-(ly+18))/17;
    int target_i=-1,count=0;
    VfsNode& dir=g_vfs.nodes[cwd];
    extern bool g_dev_mode;
    for(int i=0;i<dir.child_count;i++){
        int ci=dir.children[i]; if(ci<0||!g_vfs.nodes[ci].used) continue;
        /* Gizli öğeleri atla (dev mode değilse) */
        if(!g_dev_mode){
            const char* nm2=g_vfs.nodes[ci].name;
            bool hidden=false;
            const char* hidelist[]={"System","kernel.bin","boot.cfg","$Recycle.Bin",0};
            for(int hi=0;hidelist[hi];hi++){
                const char* h=hidelist[hi]; int hj=0;
                while(h[hj]&&nm2[hj]&&h[hj]==nm2[hj]) hj++;
                if(!h[hj]&&!nm2[hj]){hidden=true;break;}
            }
            if(hidden) continue;
        }
        if(count==row+scroll){target_i=i;break;}
        count++;
    }

    if(target_i<0){ selected=-1; return; }

    if(selected==target_i){
        /* Çift tıklama simülasyonu */
        int ci=GetChild(target_i);
        if(ci>=0&&g_vfs.nodes[ci].type==VFS_DIR){
            cwd=ci; selected=-1; scroll=0;
        } else if(ci>=0&&g_vfs.nodes[ci].type==VFS_FILE){
            /* txt dosyasını notepad'de aç */
            open_request_node = ci;
        }
    } else {
        selected=target_i;
        rename_mode=false;
    }
}

void FileMgr::KeyPress(char c){
    if(rename_mode){
        if(c=='\b'){ if(rename_cursor>0) rename_buf[--rename_cursor]=0; }
        else if(c=='\n'){
            /* Adı uygula */
            if(selected>=0&&rename_cursor>0){
                int ci=GetChild(selected);
                if(ci>=0){ fs_strcpy(g_vfs.nodes[ci].name,rename_buf); fm_persist_changes(); }
            }
            rename_mode=false;
        }
        else if(rename_cursor<VFS_NAME_LEN-1){
            rename_buf[rename_cursor++]=c; rename_buf[rename_cursor]=0;
        }
    } else {
        if(c=='r'||c=='R'){
            /* F2 yok, r tuşu ile rename */
            if(selected>=0){
                int ci=GetChild(selected);
                if(ci>=0){
                    fs_strcpy(rename_buf,g_vfs.nodes[ci].name);
                    rename_cursor=fs_strlen(rename_buf);
                    rename_mode=true;
                }
            }
        }
        if(c=='\b') DoBack();
    }
}

void FileMgr::UpdateLang(){ SetTitle(LS(S_FILES_TITLE)); }
