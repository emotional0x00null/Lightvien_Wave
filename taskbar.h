/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_TASKBAR_H
#define LIGHTOS_TASKBAR_H
/*
 * taskbar.h — Lightvien taskbar + system tray
 * ============================================================================
 *   [Start] | pinned apps | window buttons ........ [^] [net] [vol] [battery] [EN] [clock] |
 *
 * ONE geometry source: TbCompute() produces every rectangle; drawing, hover,
 * left-click and right-click all use that same TbLayout, so what you see is
 * exactly what you can click (the old taskbar duplicated these numbers in three
 * places and drifted apart).
 *
 * Tray icons open flyout panels above the bar:
 *   ^ overflow : keyboard layout, USB status, running programs, memory, power
 *   network    : Ethernet link/IP (Lightvien has NO Wi-Fi driver yet; the panel says so)
 *   volume     : slider + mute, wired to the AC'97 mixer when present
 *   battery    : percent / charging (real presence detection via ACPI; the charge
 *                level needs an AML interpreter, see kernel/power.h)
 *   clock      : month calendar
 * Other features: pinned apps, adaptive window-button width with running/active/
 * minimized indicators, tooltips, right-click menus (window: restore/minimize/
 * close; bar: show desktop, task manager, system info, clock seconds) and a
 * "show desktop" strip at the far right.
 *
 * The state lives in g_tb; shell.cpp feeds it mouse events and acts on the
 * returned TbResult (only things that need app objects: Start menu, language
 * switch, opening an app).
 */
#include <stdint.h>

/* ── tiny helpers ─────────────────────────────────────────────────────── */
static inline const char* TbT(const char* en,const char* tr){ return g_lang==LANG_TR?tr:en; }
static int TbStrLen(const char* s){ int n=0; for(;*s;s++) if(((unsigned char)*s&0xC0)!=0x80) n++; return n; }
static int TbItoa(int v,char* o){
    char t[12]; int n=0,l=0; bool neg=v<0; unsigned u=neg?(unsigned)(-v):(unsigned)v;
    do{ t[n++]=(char)('0'+u%10); u/=10; }while(u);
    if(neg) o[l++]='-';
    while(n) o[l++]=t[--n];
    o[l]=0; return l;
}
static void TbCat(char* d,const char* s){ int n=0; while(d[n]) n++; while(*s&&n<126) d[n++]=*s++; d[n]=0; }
static void TbCatInt(char* d,int v){ char t[14]; TbItoa(v,t); TbCat(d,t); }
static void TbCat2(char* d,int v){ char t[4]; t[0]=(char)('0'+(v/10)%10); t[1]=(char)('0'+v%10); t[2]=0; TbCat(d,t); }
static inline bool TbIn(int x,int y,int rx,int ry,int rw,int rh){ return x>=rx&&x<rx+rw&&y>=ry&&y<ry+rh; }

struct TbRect { int x,y,w,h; };
static inline bool TbIn(int x,int y,const TbRect& r){ return TbIn(x,y,r.x,r.y,r.w,r.h); }

static void TbLine(int x0,int y0,int x1,int y1,uint32_t c){
    int dx=x1>x0?x1-x0:x0-x1, dy=-(y1>y0?y1-y0:y0-y1), sx=x0<x1?1:-1, sy=y0<y1?1:-1, e=dx+dy;
    for(;;){ PutPixel(x0,y0,c); if(x0==x1&&y0==y1) break; int e2=2*e; if(e2>=dy){e+=dy;x0+=sx;} if(e2<=dx){e+=dx;y0+=sy;} }
}
static int TbIsqrt(int v){ int r=0; while((r+1)*(r+1)<=v) r++; return r; }
static void TbDisc(int cx,int cy,int r,uint32_t c){ RoundRectFillA(cx-r,cy-r,2*r+1,2*r+1,r,c,255); }          /* anti-aliased */
static void TbRing(int cx,int cy,int r,uint32_t c){ RoundRectBorderA(cx-r,cy-r,2*r+1,2*r+1,r,c,255); }
/* ── layout ───────────────────────────────────────────────────────────── */
enum TbKind { TB_NONE=0, TB_START, TB_PIN, TB_WIN, TB_CHEVRON, TB_NET, TB_VOL, TB_BAT, TB_LANG, TB_CLOCK, TB_DESKTOP, TB_EMPTY };
enum TbFly  { FLY_NONE=0, FLY_OVERFLOW, FLY_NET, FLY_VOL, FLY_BAT, FLY_CLOCK };

static const int TB_NPIN=4;
static const int TB_PIN_APP[TB_NPIN]={1,4,8,3};            /* Files, Terminal, Browser, Settings (all_wins[] ids) */

struct TbLayout {
    int bar_y,bar_h;
    TbRect start, pin[TB_NPIN], chevron, net, vol, bat, lang, clock, desk;
    int win_x0,win_x1,nwin,hidden,win_w;
    int win_idx[COMP_MAX];                                    /* compositor index per button */
};

static TbLayout TbCompute(Compositor& comp){
    TbLayout L;
    L.bar_h=40; L.bar_y=(int)SH-L.bar_h;
    int by=L.bar_y+3, bh=L.bar_h-6;
    L.start={2,L.bar_y+2,88,L.bar_h-4};
    int px=104;
    for(int i=0;i<TB_NPIN;i++){ L.pin[i]={px+i*36,by,32,bh}; }
    int x=(int)SW;
    L.desk   ={x-10,L.bar_y,10,L.bar_h}; x-=10;
    x-=2; L.clock={x-86,by,86,bh}; x-=86;
    x-=2; L.lang ={x-38,by,38,bh}; x-=38;
    x-=2; L.bat  ={x-70,by,70,bh}; x-=70;
    x-=2; L.vol  ={x-28,by,28,bh}; x-=28;
    x-=2; L.net  ={x-28,by,28,bh}; x-=28;
    x-=2; L.chevron={x-22,by,22,bh}; x-=22;
    L.win_x0=px+TB_NPIN*36+12; L.win_x1=x-10;
    L.nwin=0; L.hidden=0;
    for(int i=0;i<comp.count;i++){ Window* w=comp.Get(i); if(w->visible) L.win_idx[L.nwin++]=i; }
    int avail=L.win_x1-L.win_x0, n=L.nwin?L.nwin:1;
    int bw=(avail-(n-1)*4)/n; if(bw>168) bw=168;
    if(bw<64){ bw=64; int fit=(avail+4)/(bw+4); if(fit<1) fit=1; if(L.nwin>fit){ L.hidden=L.nwin-fit; L.nwin=fit; } }
    L.win_w=bw;
    return L;
}
static TbRect TbWinRect(const TbLayout& L,int k){ return {L.win_x0+k*(L.win_w+4),L.bar_y+3,L.win_w,L.bar_h-6}; }

static int TbHit(const TbLayout& L,int mx,int my,int* idx){
    if(idx) *idx=-1;
    if(my<L.bar_y||my>=L.bar_y+L.bar_h) return TB_NONE;
    if(TbIn(mx,my,L.start)) return TB_START;
    for(int i=0;i<TB_NPIN;i++) if(TbIn(mx,my,L.pin[i].x,L.bar_y,L.pin[i].w,L.bar_h)){ if(idx)*idx=i; return TB_PIN; }
    for(int k=0;k<L.nwin;k++){ TbRect r=TbWinRect(L,k); if(TbIn(mx,my,r.x,L.bar_y,r.w,L.bar_h)){ if(idx)*idx=k; return TB_WIN; } }
    if(TbIn(mx,my,L.chevron.x,L.bar_y,L.chevron.w,L.bar_h)) return TB_CHEVRON;
    if(TbIn(mx,my,L.net.x,L.bar_y,L.net.w,L.bar_h))         return TB_NET;
    if(TbIn(mx,my,L.vol.x,L.bar_y,L.vol.w,L.bar_h))         return TB_VOL;
    if(TbIn(mx,my,L.bat.x,L.bar_y,L.bat.w,L.bar_h))         return TB_BAT;
    if(TbIn(mx,my,L.lang.x,L.bar_y,L.lang.w,L.bar_h))       return TB_LANG;
    if(TbIn(mx,my,L.clock.x,L.bar_y,L.clock.w,L.bar_h))     return TB_CLOCK;
    if(TbIn(mx,my,L.desk))                                   return TB_DESKTOP;
    return TB_EMPTY;
}

/* ── state ────────────────────────────────────────────────────────────── */
struct Taskbar {
    int  fly;                      /* open flyout (TbFly) */
    bool menu_win, menu_bar;       /* right-click menus */
    int  menu_x, menu_y, menu_comp;
    bool show_seconds, drag_vol;
    int  cal_off;                  /* calendar: months relative to today */
    bool desk_shown; int desk_n; Window* desk_list[COMP_MAX];
};
static Taskbar g_tb;

enum TbAct { TBA_NONE=0, TBA_START, TBA_LANG, TBA_OPEN_APP };
struct TbResult { bool consumed; int act; int arg; };

/* ── data for the tray ────────────────────────────────────────────────── */
static void TbBatText(char* o){
    o[0]=0;
    if(!g_power.probed) power_probe();
    if(!g_power.battery_hw){ TbCat(o,"AC"); return; }
    if(!g_power.level_known){ TbCat(o,"--%"); return; }
    TbCatInt(o,g_power.percent); TbCat(o,"%");
}
static int TbNetState(){                                       /* 0 none, 1 link only, 2 online */
    if(g_net.link_up&&g_net.dhcp_done) return 2;
    if(g_net.link_up) return 1;
    return 0;
}
static int TbProcCount(){ int n=0; for(int i=0;i<PROC_MAX;i++) if(g_procs[i].state!=PS_FREE) n++; return n; }

/* ── icons ────────────────────────────────────────────────────────────── */
static void TbIconWifi(int cx,int cy,int state,uint32_t ic){
    uint32_t dim=LerpColor(ic,TP().taskbar_bot,60,100);
    int base_y=cy+6;
    for(int a=0;a<3;a++){
        int r=4+a*4; uint32_t c=(state==2||(state==1&&a<2))?ic:dim;
        for(int dx=-(r*7/10);dx<=r*7/10;dx++){ int dy=TbIsqrt(r*r-dx*dx); PutPixel(cx+dx,base_y-dy,c); PutPixel(cx+dx,base_y-dy+1,c); }
    }
    uint32_t dc=state==0?dim:ic; TbDisc(cx,base_y,1,dc);
    if(state==0){ TbLine(cx+5,cy+2,cx+10,cy+7,0xFF5555); TbLine(cx+10,cy+2,cx+5,cy+7,0xFF5555); }
}
static void TbIconVolume(int cx,int cy,int pct,bool mute,uint32_t ic){
    for(int x=-8;x<=-5;x++) for(int y=-3;y<=3;y++) PutPixel(cx+x,cy+y,ic);        /* speaker box */
    for(int x=-4;x<=0;x++){ int h=3+(x+4); for(int y=-h;y<=h;y++) PutPixel(cx+x,cy+y,ic); }  /* cone */
    if(mute||pct==0){ TbLine(cx+3,cy-4,cx+9,cy+4,0xFF5555); TbLine(cx+9,cy-4,cx+3,cy+4,0xFF5555); return; }
    int waves=pct>66?3:(pct>33?2:1);
    for(int w=0;w<waves;w++){ int r=4+w*3; for(int dy=-r*7/10;dy<=r*7/10;dy++){ int dx=TbIsqrt(r*r-dy*dy); PutPixel(cx+1+dx,cy+dy,ic); } }
}
static uint32_t TbBatColor(int pct,bool chg){
    if(chg) return 0x58D68D;
    if(pct<=15) return 0xFF5C5C;
    if(pct<=30) return 0xFFB347;
    return 0x6EE08A;
}
static void TbIconBattery(int cx,int cy,uint32_t ic){
    if(!g_power.probed) power_probe();
    if(!g_power.battery_hw){                                    /* AC / desktop: plug */
        for(int x=-4;x<=4;x++) for(int y=-1;y<=5;y++) PutPixel(cx+x,cy+y,ic);
        PutPixel(cx-2,cy-4,ic);PutPixel(cx-2,cy-3,ic);PutPixel(cx-2,cy-2,ic);
        PutPixel(cx+2,cy-4,ic);PutPixel(cx+2,cy-3,ic);PutPixel(cx+2,cy-2,ic);
        for(int y=6;y<=8;y++) PutPixel(cx,cy+y,ic);
        return;
    }
    int bx=cx-11, by=cy-5;
    DrawRectBorder(bx,by,21,11,ic);
    DrawRect(bx+21,by+3,2,5,ic);
    if(g_power.level_known){
        int w=(19*g_power.percent)/100; if(w<1&&g_power.percent>0) w=1;
        DrawRect(bx+1,by+1,w,9,TbBatColor(g_power.percent,g_power.charging));
        if(g_power.charging){                                   /* bolt */
            uint32_t bc=0x14202C;
            TbLine(cx+1,by+1,cx-3,by+6,bc); TbLine(cx-3,by+6,cx+1,by+6,bc); TbLine(cx+1,by+6,cx-2,by+9,bc);
        }
    } else {                                                    /* unknown level: hatch + "?" */
        for(int i=0;i<19;i+=4) TbLine(bx+1+i,by+9,bx+5+i,by+1,LerpColor(ic,TP().taskbar_bot,55,100));
        DrawString(cx-4,by+1,"?",ic);
    }
}
static void TbIconChevron(int cx,int cy,bool open,uint32_t ic){
    int d=open?-1:1;
    for(int i=0;i<5;i++){ PutPixel(cx-i,cy+d*(i-2),ic); PutPixel(cx+i,cy+d*(i-2),ic); PutPixel(cx-i,cy+d*(i-2)+1,ic); PutPixel(cx+i,cy+d*(i-2)+1,ic); }
}
static void TbIconApp(int app,int cx,int cy,uint32_t ic){
    switch(app){
    case 1:  /* Files: folder */
        DrawRect(cx-9,cy-6,8,3,0xF0B33A); DrawRect(cx-9,cy-3,18,11,0xFBC95A); DrawRect(cx-9,cy-3,18,2,0xFFDE8A);
        DrawRectBorder(cx-9,cy-3,18,11,0xB07A12); break;
    case 4:  /* Terminal */
        DrawRect(cx-9,cy-7,18,14,0x10161C); DrawRectBorder(cx-9,cy-7,18,14,0x4A5A68);
        TbLine(cx-6,cy-3,cx-3,cy,0x58D68D); TbLine(cx-3,cy,cx-6,cy+3,0x58D68D); DrawRect(cx,cy+3,6,2,0x58D68D); break;
    case 8:  /* Browser: globe */
        TbDisc(cx,cy,8,0x3B8FD9); TbRing(cx,cy,8,0xC8E6FF);
        TbLine(cx-8,cy,cx+8,cy,0xC8E6FF); TbLine(cx,cy-8,cx,cy+8,0xC8E6FF);
        for(int dy=-6;dy<=6;dy++){ int h=TbIsqrt(36-dy*dy)*5/10; PutPixel(cx-h,cy+dy,0xC8E6FF); PutPixel(cx+h,cy+dy,0xC8E6FF); }
        break;
    case 3:  /* Settings: gear */
        for(int a=0;a<8;a++){ int dx[8]={0,5,7,5,0,-5,-7,-5}, dy[8]={-7,-5,0,5,7,5,0,-5}; DrawRect(cx+dx[a]-1,cy+dy[a]-1,3,3,ic); }
        TbDisc(cx,cy,5,ic); TbDisc(cx,cy,2,TP().taskbar_bot); break;
    default: DrawRect(cx-7,cy-7,14,14,ic);
    }
}

/* ── flyout geometry (shared by draw and click) ───────────────────────── */
static TbRect TbFlyRect(const TbLayout& L,int fly){
    int w=260,h=150; const TbRect* a=&L.chevron;
    switch(fly){
        case FLY_OVERFLOW: w=300;h=196;a=&L.chevron; break;
        case FLY_NET:      w=336;h=236;a=&L.net;     break;
        case FLY_VOL:      w=264;h=128;a=&L.vol;     break;
        case FLY_BAT:      w=270;h=(!g_power.battery_hw?118:(!g_power.level_known?136:168));a=&L.bat; break;
        case FLY_CLOCK:    w=284;h=292;a=&L.clock;   break;
    }
    int x=a->x+a->w/2-w/2; if(x>(int)SW-w-6) x=(int)SW-w-6; if(x<6) x=6;
    return {x,L.bar_y-h-8,w,h};
}
static TbRect TbSliderRect(const TbRect& f){ return {f.x+18,f.y+66,f.w-36,8}; }
static TbRect TbMuteRect(const TbRect& f){ return {f.x+f.w-18-96,f.y+f.h-34,96,24}; }
static TbRect TbOpenRect(const TbRect& f){ return {f.x+18,f.y+f.h-34,f.w-36,24}; }
static TbRect TbRowRect(const TbRect& f,int i){ return {f.x+8,f.y+36+i*30,f.w-16,28}; }
static TbRect TbCalPrev(const TbRect& f){ return {f.x+f.w-62,f.y+8,24,22}; }
static TbRect TbCalNext(const TbRect& f){ return {f.x+f.w-34,f.y+8,24,22}; }

/* ── calendar maths ───────────────────────────────────────────────────── */
static int TbDow(int y,int m,int d){ static const int t[]={0,3,2,5,0,3,5,1,4,6,2,4}; if(m<3) y-=1; return (y+y/4-y/100+y/400+t[m-1]+d)%7; }
static int TbDim(int y,int m){ static const int d[]={31,28,31,30,31,30,31,31,30,31,30,31}; if(m==2&&((y%4==0&&y%100!=0)||y%400==0)) return 29; return d[m-1]; }
static const char* TbMonth(int m){
    static const char* en[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
    static const char* tr[]={"Ocak","Şubat","Mart","Nisan","Mayıs","Haziran","Temmuz","Ağustos","Eylül","Ekim","Kasım","Aralık"};
    return (g_lang==LANG_TR?tr:en)[(m-1)%12];
}

/* ── drawing ──────────────────────────────────────────────────────────── */
static uint32_t TbPanel(){ return LerpColor(TP().taskbar_bot,0x000000,30,100); }
static void TbDrawPanel(const TbRect& f,const char* title){
    DrawShadow(f.x,f.y,f.w,f.h);
    DrawRoundRect(f.x,f.y,f.w,f.h,8,TbPanel());
    DrawRoundRectBorder(f.x,f.y,f.w,f.h,8,LerpColor(TbPanel(),0xFFFFFF,25,100));
    if(title) DrawString(f.x+14,f.y+12,title,WP_TitleText(true));
    DrawRect(f.x+10,f.y+28,f.w-20,1,LerpColor(TbPanel(),0xFFFFFF,18,100));
}
static void TbButton(const TbRect& r,const char* label,bool hot){
    uint32_t c=hot?BrightColor(WP_TitleTop(true),118):WP_TitleTop(true);
    DrawRoundRect(r.x,r.y,r.w,r.h,4,c);
    DrawRoundRectBorder(r.x,r.y,r.w,r.h,4,LerpColor(c,0x000000,30,100));
    DrawStringCentered(r.x+r.w/2,r.y+r.h/2-4,label,WP_TitleText(true));
}
static void TbRow(const TbRect& r,bool hot,const char* label,const char* value,uint32_t vcol){
    if(hot) DrawRoundRect(r.x,r.y,r.w,r.h,4,LerpColor(TbPanel(),0xFFFFFF,14,100));
    DrawString(r.x+8,r.y+r.h/2-4,label,LerpColor(WP_TitleText(true),TbPanel(),30,100));
    DrawString(r.x+8+(int)(TbStrLen(label)+1)*9,r.y+r.h/2-4,value,vcol);
}

static void TbFlyoutOverflow(const TbRect& f,Mouse& m){
    TbDrawPanel(f,TbT("Hidden icons & status","Gizli simgeler ve durum"));
    uint32_t tx=WP_TitleText(true);
    char b[128];
    b[0]=0; TbCat(b,g_lang==LANG_TR?"TR":"EN");  TbCat(b,TbT("  (click to switch)","  (değiştirmek için tıkla)"));
    TbRow(TbRowRect(f,0),TbIn(m.x,m.y,TbRowRect(f,0)),TbT("Keyboard:","Klavye:"),b,0xFFCC44);
    TbRow(TbRowRect(f,1),TbIn(m.x,m.y,TbRowRect(f,1)),"",g_usb_status,0x9FE8B0);
    b[0]=0; TbCatInt(b,TbProcCount()); TbCat(b,TbT(" running","  çalışıyor"));
    TbRow(TbRowRect(f,2),TbIn(m.x,m.y,TbRowRect(f,2)),TbT("Programs:","Programlar:"),b,tx);
    uint32_t tot=page_allocator_total_count(), fre=page_allocator_free_count(), used=tot>fre?tot-fre:0;
    b[0]=0; TbCatInt(b,(int)(used*4/1024)); TbCat(b," / "); TbCatInt(b,(int)(tot*4/1024)); TbCat(b," MB");
    TbRow(TbRowRect(f,3),TbIn(m.x,m.y,TbRowRect(f,3)),TbT("Memory:","Bellek:"),b,tx);
    TbBatText(b); TbCat(b,"  ");
    TbRow(TbRowRect(f,4),TbIn(m.x,m.y,TbRowRect(f,4)),TbT("Power:","Güç:"),b,0x9FD6FF);
}
static void TbCut(char* o,const char* s,int maxc){            /* copy at most maxc characters, "~" if cut */
    int n=0,c=0; while(s[n]&&c<maxc){ if(((unsigned char)s[n]&0xC0)!=0x80) c++; o[n]=s[n]; n++; }
    o[n]=0; if(s[n]&&n>0) o[n-1]='~';
}
static void TbFlyoutNet(const TbRect& f,Mouse& m){
    TbDrawPanel(f,TbT("Network","Ağ"));
    if(!g_netprobe.probed) pci_net_probe();
    const NetProbe& np=g_netprobe;
    int st=TbNetState(); uint32_t tx=WP_TitleText(true), dim=LerpColor(tx,TbPanel(),45,100);
    const int maxc=(f.w-32)/9; char b[64]; int y=f.y+38;
    /* ---- Ethernet ---- */
    DrawString(f.x+16,y,"Ethernet",tx);
    DrawString(f.x+16+80,y,st==2?TbT("Connected","Bağlı"):(st==1?TbT("Link up, no IP","Bağlantı var, IP yok"):TbT("Not connected","Bağlı değil")),st==2?0x6EE08A:(st==1?0xFFB347:0xFF7B7B));
    y+=18;
    if(np.n_eth){
        TbCut(b,np.eth_name,maxc); DrawString(f.x+16,y,b,dim); y+=16;
        if(np.eth_driver) DrawString(f.x+16,y,TbT("Driver: available","Sürücü: var"),0x6EE08A);
        else DrawString(f.x+16,y,TbT("No driver in Lightvien for this chip","Bu çip için Lightvien'de sürücü yok"),0xFFB347);
    } else DrawString(f.x+16,y,TbT("No Ethernet adapter on PCI","PCI'da Ethernet adaptörü yok"),dim);
    y+=18;
    if(st==2){
        char ip[40]; ip[0]=0; uint32_t a4=g_net.my_ip;
        TbCatInt(ip,(int)(a4&255)); TbCat(ip,"."); TbCatInt(ip,(int)((a4>>8)&255)); TbCat(ip,"."); TbCatInt(ip,(int)((a4>>16)&255)); TbCat(ip,"."); TbCatInt(ip,(int)(a4>>24));
        DrawString(f.x+16,y,"IP",dim); DrawString(f.x+16+80,y,ip,tx); y+=18;
    }
    DrawRect(f.x+10,y-3,f.w-20,1,LerpColor(TbPanel(),0xFFFFFF,18,100)); y+=6;
    /* ---- Wi-Fi ---- */
    DrawString(f.x+16,y,"Wi-Fi",tx);
    DrawString(f.x+16+80,y,np.n_wifi?TbT("Adapter found","Adaptör bulundu"):TbT("Not found on PCI","PCI'da bulunamadı"),np.n_wifi?0xFFB347:0xFF7B7B);
    y+=18;
    if(np.n_wifi){
        TbCut(b,np.wifi_name,maxc); DrawString(f.x+16,y,b,dim); y+=16;
        DrawString(f.x+16,y,TbT("No Wi-Fi driver in Lightvien yet","Lightvien'de henüz Wi-Fi sürücüsü yok"),0xFFB347); y+=16;
    } else {
        DrawString(f.x+16,y,TbT("Not a PCI device here. A USB Wi-Fi","PCI'da yok. USB Wi-Fi adaptörü"),dim); y+=14;
        DrawString(f.x+16,y,TbT("dongle needs the USB driver.","için USB sürücüsü gerekir."),dim); y+=16;
    }
    TbRect o=TbOpenRect(f); TbButton(o,TbT("Open Browser","Tarayıcıyı aç"),TbIn(m.x,m.y,o));
}
static void TbFlyoutVol(const TbRect& f,Mouse& m){
    TbDrawPanel(f,TbT("Volume","Ses"));
    TbRect s=TbSliderRect(f);
    uint32_t acc=WP_FrameFoc();
    DrawRoundRect(s.x,s.y,s.w,s.h,4,LerpColor(TbPanel(),0xFFFFFF,22,100));
    int kx=s.x+(s.w*g_vol_pct)/100;
    DrawRoundRect(s.x,s.y,kx-s.x>6?kx-s.x:6,s.h,4,(g_vol_mute?0x6A7480:acc));
    DrawRoundRect(kx-6,s.y-5,12,18,4,0xF2F6FA);
    char b[16]; b[0]=0; TbCatInt(b,g_vol_mute?0:g_vol_pct); TbCat(b,"%");
    DrawString(f.x+f.w-18-(int)TbStrLen(b)*9,f.y+40,b,WP_TitleText(true));
    DrawString(f.x+18,f.y+40,g_vol_mute?TbT("Muted","Sessiz"):TbT("Output","Çıkış"),LerpColor(WP_TitleText(true),TbPanel(),30,100));
    DrawString(f.x+18,f.y+f.h-26,g_ac97_ok?"AC'97":TbT("PC speaker","PC hoparlör"),LerpColor(WP_TitleText(true),TbPanel(),45,100));
    TbRect mu=TbMuteRect(f); TbButton(mu,g_vol_mute?TbT("Unmute","Sesi aç"):TbT("Mute","Sessiz"),TbIn(m.x,m.y,mu));
}
static void TbFlyoutBat(const TbRect& f,Mouse& m){
    TbDrawPanel(f,TbT("Battery","Pil"));
    if(!g_power.probed) power_probe();
    uint32_t tx=WP_TitleText(true), dim=LerpColor(tx,TbPanel(),45,100);
    int y=f.y+40; char b[64];
    if(!g_power.battery_hw){
        DrawString(f.x+16,y,TbT("No battery detected","Pil algılanmadı"),tx); y+=22;
        DrawString(f.x+16,y,TbT("Running on AC power.","Şebeke gücüyle çalışıyor."),0x6EE08A); y+=22;
        DrawString(f.x+16,y,g_power.mobile?TbT("(laptop profile, but no ACPI battery)","(dizüstü profili, ACPI pili yok)"):TbT("Desktop or virtual machine.","Masaüstü veya sanal makine."),dim);
    } else if(!g_power.level_known){
        DrawString(f.x+16,y,TbT("Battery detected","Pil algılandı"),tx); y+=22;
        DrawString(f.x+16,y,"--%",0xFFB347); y+=24;
        DrawString(f.x+16,y,TbT("Charge level is not readable yet:","Şarj seviyesi henüz okunamıyor:"),dim); y+=14;
        DrawString(f.x+16,y,TbT("needs an ACPI AML interpreter.","ACPI AML yorumlayıcısı gerekir."),dim);
    } else {
        b[0]=0; TbCatInt(b,g_power.percent); TbCat(b,"%");
        DrawStringCentered(f.x+52,y+4,b,TbBatColor(g_power.percent,g_power.charging));
        DrawString(f.x+104,y,g_power.charging?TbT("Charging","Şarj oluyor"):TbT("On battery","Pilde"),tx);
        DrawString(f.x+104,y+18,g_power.ac_online?TbT("AC adapter: connected","Adaptör: bağlı"):TbT("AC adapter: unplugged","Adaptör: çıkarılı"),dim);
        y+=44;
        DrawRoundRect(f.x+16,y,f.w-32,12,5,LerpColor(TbPanel(),0xFFFFFF,20,100));
        int w=(f.w-32)*g_power.percent/100; if(w>=6) DrawRoundRect(f.x+16,y,w,12,5,TbBatColor(g_power.percent,g_power.charging));
        y+=22;
        if(g_power.minutes>=0){
            b[0]=0; TbCatInt(b,g_power.minutes/60); TbCat(b,"h "); TbCatInt(b,g_power.minutes%60); TbCat(b,"m ");
            TbCat(b,g_power.charging?TbT("until full","dolmasına"):TbT("remaining","kaldi"));
            DrawString(f.x+16,y,b,dim);
        }
        if(g_power.simulated) DrawString(f.x+16,f.y+f.h-26,TbT("(simulated: 'battery off')","(simülasyon: 'battery off')"),0xFFB347);
    }
    (void)m;
}
static void TbFlyoutClock(const TbRect& f,Mouse& m){
    RtcTime t=rtc_get();
    int mon=(int)t.month-1+g_tb.cal_off, yr=(int)t.year;
    while(mon<0){ mon+=12; yr--; } while(mon>11){ mon-=12; yr++; }
    TbDrawPanel(f,0);
    char b[48]; b[0]=0; TbCat(b,TbMonth(mon+1)); TbCat(b," "); TbCatInt(b,yr);
    DrawString(f.x+14,f.y+12,b,WP_TitleText(true));
    TbRect pv=TbCalPrev(f), nx=TbCalNext(f);
    TbButton(pv,"<",TbIn(m.x,m.y,pv)); TbButton(nx,">",TbIn(m.x,m.y,nx));
    uint32_t tx=WP_TitleText(true), dim=LerpColor(tx,TbPanel(),45,100);
    static const char* dn_en[]={"Mo","Tu","We","Th","Fr","Sa","Su"};
    static const char* dn_tr[]={"Pt","Sa","Ca","Pe","Cu","Ct","Pz"};
    int cw=36, ch=26, gx=f.x+16, gy=f.y+38;
    for(int i=0;i<7;i++) DrawStringCentered(gx+i*cw+cw/2,gy+4,(g_lang==LANG_TR?dn_tr:dn_en)[i],i>=5?0xFFB347:dim);
    int first=(TbDow(yr,mon+1,1)+6)%7, dim_n=TbDim(yr,mon+1);
    bool this_month=(g_tb.cal_off==0);
    for(int d=1;d<=dim_n;d++){
        int slot=first+d-1, col=slot%7, row=slot/7;
        int cx=gx+col*cw, cy=gy+22+row*ch;
        if(this_month && d==(int)t.day){
            DrawRoundRect(cx+2,cy,cw-4,ch-4,5,WP_FrameFoc());
        }
        char ds[4]; ds[0]=0; TbCatInt(ds,d);
        DrawStringCentered(cx+cw/2,cy+ch/2-6,ds,(this_month&&d==(int)t.day)?0xFFFFFF:(col>=5?0xFFB347:tx));
    }
    /* footer: full date and time */
    DrawRect(f.x+10,f.y+f.h-40,f.w-20,1,LerpColor(TbPanel(),0xFFFFFF,18,100));
    char z[64]; z[0]=0; TbCatInt(z,(int)t.day); TbCat(z," "); TbCat(z,TbMonth((int)t.month)); TbCat(z," "); TbCatInt(z,(int)t.year);
    DrawString(f.x+16,f.y+f.h-28,z,tx);
    z[0]=0; TbCat2(z,t.hour); TbCat(z,":"); TbCat2(z,t.min); TbCat(z,":"); TbCat2(z,t.sec);
    DrawString(f.x+f.w-16-8*9,f.y+f.h-28,z,dim);
}

/* ── menus ────────────────────────────────────────────────────────────── */
static const int TB_MENU_W=248, TB_MENU_ROW=28;
static int TbMenuCount(){ return g_tb.menu_win?3:5; }
static TbRect TbMenuRect(){
    int n=TbMenuCount(), h=n*TB_MENU_ROW+8; int x=g_tb.menu_x, y=g_tb.menu_y-h;
    if(x+TB_MENU_W>(int)SW-4) x=(int)SW-TB_MENU_W-4; if(x<4) x=4; if(y<4) y=4;
    return {x,y,TB_MENU_W,h};
}
static void TbMenuLabel(int i,char* o,Compositor& comp){
    o[0]=0;
    if(g_tb.menu_win){
        Window* w=comp.Get(g_tb.menu_comp);
        bool front=(g_tb.menu_comp==comp.count-1)&&!(w&&w->minimized);
        if(i==0) TbCat(o,(w&&w->minimized)?TbT("Restore","Geri yükle"):(front?TbT("Minimize","Küçült"):TbT("Bring to front","Öne getir")));
        if(i==1) TbCat(o,(w&&w->maximized)?TbT("Restore size","Boyutu geri al"):TbT("Maximize","Büyüt"));
        if(i==2) TbCat(o,TbT("Close","Kapat"));
    } else {
        if(i==0) TbCat(o,TbT("Show desktop","Masaüstünü göster"));
        if(i==1) TbCat(o,TbT("Task Manager","Görev Yöneticisi"));
        if(i==2) TbCat(o,TbT("System Information","Sistem Bilgisi"));
        if(i==3) TbCat(o,TbT("Settings","Ayarlar"));
        if(i==4){ TbCat(o,g_tb.show_seconds?"[x] ":"[ ] "); TbCat(o,TbT("Clock: show seconds","Saat: saniyeyi göster")); }
    }
}

/* ── drawing entry point ──────────────────────────────────────────────── */
static void TbDrawBar(Compositor& comp,Mouse& m,bool qmenu_open){
    TbLayout L=TbCompute(comp);
    uint32_t bar_top=TP().taskbar_top, bar_bot=TP().taskbar_bot;
    uint32_t tx=WP_TitleText(true), ic=tx;
    DrawGradientV(0,L.bar_y,(int)SW,L.bar_h,BrightColor(bar_top,108),bar_bot);
    DrawRect(0,L.bar_y,(int)SW,1,BrightColor(bar_top,150));
    DrawRect(0,L.bar_y+1,(int)SW,1,LerpColor(bar_top,0x000000,20,100));
    int hk_idx; int hk=TbHit(L,m.x,m.y,&hk_idx);
    auto sepv=[&](int x){ DrawRect(x,L.bar_y+7,1,L.bar_h-14,LerpColor(bar_top,0x000000,30,100)); DrawRect(x+1,L.bar_y+7,1,L.bar_h-14,LerpColor(bar_top,0xFFFFFF,15,100)); };
    auto hot=[&](const TbRect& r,bool on,bool pressed){
        if(!on&&!pressed) return;
        uint32_t c=pressed?LerpColor(bar_top,0x000000,18,100):BrightColor(bar_top,122);
        DrawRoundRect(r.x,r.y,r.w,r.h,3,c);
    };

    /* Start */
    { const TbRect& r=L.start; bool shov=(hk==TB_START);
      uint32_t qcol=qmenu_open?LerpColor(WP_TitleTop(true),0x000000,15,100):(shov?BrightColor(WP_TitleTop(true),112):WP_TitleTop(true));
      DrawRoundRect(r.x,r.y,r.w,r.h,3,qcol);
      if(!qmenu_open) DrawRect(r.x+1,r.y+1,r.w-2,1,BrightColor(qcol,140));
      DrawRoundRectBorder(r.x,r.y,r.w,r.h,3,LerpColor(qcol,0x000000,30,100));
      DrawStringCentered(r.x+r.w/2,r.y+r.h/2-4,LS(S_MENU_TITLE),WP_TitleText(true)); }
    sepv(96);

    /* pinned apps */
    for(int i=0;i<TB_NPIN;i++){
        hot(L.pin[i],hk==TB_PIN&&hk_idx==i,false);
        TbIconApp(TB_PIN_APP[i],L.pin[i].x+L.pin[i].w/2,L.bar_y+L.bar_h/2,ic);
    }
    sepv(L.win_x0-8);

    /* window buttons */
    for(int k=0;k<L.nwin;k++){
        int ci=L.win_idx[k]; Window* ww=comp.Get(ci); TbRect r=TbWinRect(L,k);
        bool act=(ci==comp.count-1)&&!ww->minimized, bhov=(hk==TB_WIN&&hk_idx==k);
        uint32_t bcol=act?LerpColor(WP_TitleTop(true),0x000000,10,100):(bhov?BrightColor(bar_top,118):LerpColor(bar_top,0x000000,6,100));
        DrawRoundRect(r.x,r.y,r.w,r.h,3,bcol);
        DrawRoundRectBorder(r.x,r.y,r.w,r.h,3,LerpColor(bcol,0x000000,25,100));
        /* running indicator along the bottom: long+bright = active, short = open, dots = minimized */
        if(act) DrawRect(r.x+4,r.y+r.h-3,r.w-8,2,WP_FrameFoc());
        else if(ww->minimized){ for(int d=r.x+r.w/2-10;d<r.x+r.w/2+10;d+=5) DrawRect(d,r.y+r.h-3,2,2,LerpColor(tx,bar_bot,40,100)); }
        else DrawRect(r.x+r.w/2-8,r.y+r.h-3,16,2,LerpColor(tx,bar_bot,40,100));
        /* coloured badge from the title's first letter */
        uint32_t seed=(uint32_t)(unsigned char)ww->title[0]*2654435761u;
        uint32_t bc=LerpColor(0x4F8FD6,0x58C79A,(int)((seed>>8)&63),63);
        DrawRoundRect(r.x+6,r.y+(r.h-16)/2,16,16,3,bc);
        char one[2]={ww->title[0]?ww->title[0]:'?',0}; DrawStringCentered(r.x+14,r.y+(r.h-16)/2+4,one,0xFFFFFF);
        int maxc=(r.w-34)/9; if(maxc<0) maxc=0;
        char tb[40]; int j=0;
        while(ww->title[j]&&j<maxc&&j<38){tb[j]=ww->title[j];j++;}
        if(ww->title[j]&&j>0){tb[j-1]='~';} tb[j]=0;
        DrawString(r.x+28,r.y+r.h/2-6,tb,act?WP_TitleText(true):LerpColor(WP_TitleText(true),bar_top,ww->minimized?55:30,100));
    }
    if(L.hidden>0){ char hs[8]="+"; TbCatInt(hs,L.hidden); DrawString(L.win_x1-(int)TbStrLen(hs)*9,L.bar_y+L.bar_h/2-4,hs,0xFFB347); }

    /* tray */
    sepv(L.chevron.x-6);
    hot(L.chevron,hk==TB_CHEVRON,g_tb.fly==FLY_OVERFLOW);
    TbIconChevron(L.chevron.x+L.chevron.w/2,L.bar_y+L.bar_h/2,g_tb.fly==FLY_OVERFLOW,ic);
    hot(L.net,hk==TB_NET,g_tb.fly==FLY_NET);
    TbIconWifi(L.net.x+L.net.w/2,L.bar_y+L.bar_h/2,TbNetState(),ic);
    hot(L.vol,hk==TB_VOL,g_tb.fly==FLY_VOL);
    TbIconVolume(L.vol.x+L.vol.w/2,L.bar_y+L.bar_h/2,g_vol_pct,g_vol_mute,ic);
    hot(L.bat,hk==TB_BAT,g_tb.fly==FLY_BAT);
    { char bt[8]; TbBatText(bt);
      TbIconBattery(L.bat.x+15,L.bar_y+L.bar_h/2,ic);
      uint32_t bcol=(g_power.battery_hw&&g_power.level_known&&g_power.percent<=15&&!g_power.charging)?0xFF7B7B:tx;
      DrawString(L.bat.x+30,L.bar_y+L.bar_h/2-4,bt,bcol); }
    { /* keyboard layout */
      const TbRect& r=L.lang; bool lh=(hk==TB_LANG);
      uint32_t lcol=lh?BrightColor(bar_top,118):LerpColor(bar_top,0x000000,6,100);
      DrawRoundRect(r.x,r.y,r.w,r.h,2,lcol); DrawRoundRectBorder(r.x,r.y,r.w,r.h,2,LerpColor(lcol,0x000000,25,100));
      DrawStringCentered(r.x+r.w/2,r.y+r.h/2-4,LS(S_LANGUAGE),0xFFCC44); }
    { /* clock + date */
      hot(L.clock,hk==TB_CLOCK,g_tb.fly==FLY_CLOCK);
      RtcTime t=rtc_get(); char ts[12]; ts[0]=0; TbCat2(ts,t.hour); TbCat(ts,":"); TbCat2(ts,t.min);
      if(g_tb.show_seconds){ TbCat(ts,":"); TbCat2(ts,t.sec); }
      DrawStringCentered(L.clock.x+L.clock.w/2,L.bar_y+L.bar_h/2-10,ts,tx);
      char ds[16]; ds[0]=0; TbCat2(ds,t.day); TbCat(ds,"."); TbCat2(ds,t.month); TbCat(ds,"."); TbCat2(ds,(int)t.year%100);
      DrawStringCentered(L.clock.x+L.clock.w/2,L.bar_y+L.bar_h/2+2,ds,LerpColor(tx,bar_top,35,100)); }
    /* show-desktop strip */
    { bool on=(hk==TB_DESKTOP);
      DrawRect(L.desk.x,L.bar_y+2,1,L.bar_h-2,LerpColor(bar_top,0x000000,35,100));
      DrawRect(L.desk.x+1,L.bar_y+2,L.desk.w-1,L.bar_h-2,on?BrightColor(bar_top,135):LerpColor(bar_top,0x000000,8,100)); }
}

/* Flyouts, context menus and tooltips: drawn after the windows and the bar. */
static void TbDrawOverlays(Compositor& comp,Mouse& m){
    TbLayout L=TbCompute(comp);
    if(g_tb.fly){
        TbRect f=TbFlyRect(L,g_tb.fly);
        switch(g_tb.fly){
            case FLY_OVERFLOW: TbFlyoutOverflow(f,m); break;
            case FLY_NET:      TbFlyoutNet(f,m);      break;
            case FLY_VOL:      TbFlyoutVol(f,m);      break;
            case FLY_BAT:      TbFlyoutBat(f,m);      break;
            case FLY_CLOCK:    TbFlyoutClock(f,m);    break;
        }
    }
    if(g_tb.menu_win||g_tb.menu_bar){
        TbRect r=TbMenuRect(); int n=TbMenuCount();
        DrawShadow(r.x,r.y,r.w,r.h);
        DrawRoundRect(r.x,r.y,r.w,r.h,6,TbPanel());
        DrawRoundRectBorder(r.x,r.y,r.w,r.h,6,LerpColor(TbPanel(),0xFFFFFF,25,100));
        for(int i=0;i<n;i++){
            TbRect row={r.x+4,r.y+4+i*TB_MENU_ROW,r.w-8,TB_MENU_ROW};
            if(TbIn(m.x,m.y,row)) DrawRoundRect(row.x,row.y,row.w,row.h,4,LerpColor(TbPanel(),0xFFFFFF,16,100));
            char lb[40]; TbMenuLabel(i,lb,comp);
            DrawString(row.x+10,row.y+row.h/2-4,lb,WP_TitleText(true));
        }
    }
    /* tooltip for whatever is under the pointer (hidden while a flyout/menu is open) */
    if(!g_tb.fly&&!g_tb.menu_win&&!g_tb.menu_bar){
        int idx; int k=TbHit(L,m.x,m.y,&idx); char tip[96]; tip[0]=0;
        switch(k){
            case TB_PIN: { static const char* en[]={"Files","Terminal","Browser","Settings"}; static const char* tr[]={"Dosyalar","Terminal","Tarayıcı","Ayarlar"}; TbCat(tip,(g_lang==LANG_TR?tr:en)[idx]); } break;
            case TB_WIN: { Window* w=comp.Get(L.win_idx[idx]); if(TbStrLen(w->title)*9>L.win_w-34) TbCat(tip,w->title); } break;
            case TB_CHEVRON: TbCat(tip,TbT("Show hidden icons","Gizli simgeleri göster")); break;
            case TB_NET: TbCat(tip,TbT("Network: ","Ağ: ")); TbCat(tip,TbNetState()==2?TbT("connected","bağlı"):TbT("not connected","bağlı değil")); break;
            case TB_VOL: TbCat(tip,TbT("Volume: ","Ses: ")); if(g_vol_mute) TbCat(tip,TbT("muted","sessiz")); else { TbCatInt(tip,g_vol_pct); TbCat(tip,"%"); } break;
            case TB_BAT: { char bt[8]; TbBatText(bt); TbCat(tip,TbT("Battery: ","Pil: ")); TbCat(tip,bt);
                           if(g_power.battery_hw&&g_power.level_known) TbCat(tip,g_power.charging?TbT(" (charging)"," (şarj oluyor)"):TbT(" (on battery)"," (pilde)")); } break;
            case TB_LANG: TbCat(tip,TbT("Keyboard layout (click to switch)","Klavye düzeni (değiştirmek için tıkla)")); break;
            case TB_CLOCK: { RtcTime t=rtc_get(); TbCatInt(tip,(int)t.day); TbCat(tip," "); TbCat(tip,TbMonth((int)t.month)); TbCat(tip," "); TbCatInt(tip,(int)t.year); } break;
            case TB_DESKTOP: TbCat(tip,TbT("Show desktop","Masaüstünü göster")); break;
        }
        if(tip[0]){
            int tw=TbStrLen(tip)*9+16, tx2=m.x-tw/2; if(tx2+tw>(int)SW-4) tx2=(int)SW-tw-4; if(tx2<4) tx2=4;
            int ty=L.bar_y-28;
            DrawShadow(tx2,ty,tw,22);
            DrawRoundRect(tx2,ty,tw,22,4,TbPanel());
            DrawRoundRectBorder(tx2,ty,tw,22,4,LerpColor(TbPanel(),0xFFFFFF,25,100));
            DrawString(tx2+8,ty+7,tip,WP_TitleText(true));
        }
    }
}

/* ── input ────────────────────────────────────────────────────────────── */
static void TbCloseAll(){ g_tb.fly=FLY_NONE; g_tb.menu_win=g_tb.menu_bar=false; g_tb.drag_vol=false; }

static void TbSetVolumeFromX(const TbRect& s,int mx){
    int v=(mx-s.x)*100/s.w; if(v<0) v=0; if(v>100) v=100;
    g_vol_pct=v; if(v>0) g_vol_mute=false;
    sound_apply_volume();
}
static void TbShowDesktop(Compositor& comp){
    if(!g_tb.desk_shown){
        g_tb.desk_n=0;
        for(int i=0;i<comp.count;i++){ Window* w=comp.Get(i); if(w->visible&&!w->minimized&&g_tb.desk_n<COMP_MAX){ g_tb.desk_list[g_tb.desk_n++]=w; w->minimized=true; } }
        g_tb.desk_shown=g_tb.desk_n>0;
    } else {
        for(int k=0;k<g_tb.desk_n;k++){ Window* w=g_tb.desk_list[k]; if(w->visible) w->minimized=false; }
        g_tb.desk_shown=false; g_tb.desk_n=0;
    }
}

/* Left button pressed. consumed=true means the click belonged to the taskbar / a flyout
 * and the desktop must not also react to it. */
static TbResult TbClick(Compositor& comp,Mouse& m){
    TbResult res={false,TBA_NONE,0};
    TbLayout L=TbCompute(comp);
    int idx; int k=TbHit(L,m.x,m.y,&idx);

    /* menus first */
    if(g_tb.menu_win||g_tb.menu_bar){
        TbRect r=TbMenuRect(); int n=TbMenuCount();
        bool inside=TbIn(m.x,m.y,r);
        if(inside){
            int i=(m.y-(r.y+4))/TB_MENU_ROW; if(i<0) i=0; if(i>=n) i=n-1;
            if(g_tb.menu_win){
                Window* w=comp.Get(g_tb.menu_comp);
                if(w){
                    if(i==0){ if(w->minimized){ w->minimized=false; comp.BringToFront(g_tb.menu_comp); }
                              else if(g_tb.menu_comp==comp.count-1) w->Minimize(); else comp.BringToFront(g_tb.menu_comp); }
                    else if(i==1){ w->DoMaximize(); comp.BringToFront(g_tb.menu_comp); }
                    else if(i==2){ w->Close(); }
                }
            } else {
                if(i==0) TbShowDesktop(comp);
                else if(i==1){ res.act=TBA_OPEN_APP; res.arg=10; }
                else if(i==2){ res.act=TBA_OPEN_APP; res.arg=6; }
                else if(i==3){ res.act=TBA_OPEN_APP; res.arg=3; }
                else if(i==4) g_tb.show_seconds=!g_tb.show_seconds;
            }
            TbCloseAll(); res.consumed=true; return res;
        }
        TbCloseAll();                                           /* click elsewhere closes, then proceeds */
    }

    /* inside an open flyout */
    if(g_tb.fly){
        TbRect f=TbFlyRect(L,g_tb.fly);
        if(TbIn(m.x,m.y,f)){
            res.consumed=true;
            switch(g_tb.fly){
            case FLY_OVERFLOW:
                for(int i=0;i<5;i++) if(TbIn(m.x,m.y,TbRowRect(f,i))){
                    if(i==0){ res.act=TBA_LANG; }
                    else if(i==1||i==3){ res.act=TBA_OPEN_APP; res.arg=6; g_tb.fly=FLY_NONE; }
                    else if(i==2){ res.act=TBA_OPEN_APP; res.arg=10; g_tb.fly=FLY_NONE; }
                    else if(i==4){ g_tb.fly=FLY_BAT; }
                } break;
            case FLY_NET: if(TbIn(m.x,m.y,TbOpenRect(f))){ res.act=TBA_OPEN_APP; res.arg=8; g_tb.fly=FLY_NONE; } break;
            case FLY_VOL: {
                TbRect s=TbSliderRect(f);
                if(TbIn(m.x,m.y,s.x-8,s.y-8,s.w+16,s.h+16)){ g_tb.drag_vol=true; TbSetVolumeFromX(s,m.x); }
                else if(TbIn(m.x,m.y,TbMuteRect(f))){ g_vol_mute=!g_vol_mute; sound_apply_volume(); }
            } break;
            case FLY_CLOCK:
                if(TbIn(m.x,m.y,TbCalPrev(f))) g_tb.cal_off--;
                else if(TbIn(m.x,m.y,TbCalNext(f))) g_tb.cal_off++;
                break;
            }
            return res;
        }
        /* click outside: close; a click on a tray button toggles below */
    }

    switch(k){
    case TB_START: TbCloseAll(); res.consumed=true; res.act=TBA_START; return res;
    case TB_PIN:   TbCloseAll(); res.consumed=true; res.act=TBA_OPEN_APP; res.arg=TB_PIN_APP[idx]; return res;
    case TB_WIN: {
        TbCloseAll(); res.consumed=true;
        int ci=L.win_idx[idx]; Window* w=comp.Get(ci);
        if(w->minimized){ w->minimized=false; comp.BringToFront(ci); }
        else if(ci==comp.count-1) w->Minimize();
        else comp.BringToFront(ci);
        g_tb.desk_shown=false; return res; }
    case TB_CHEVRON: case TB_NET: case TB_VOL: case TB_BAT: case TB_CLOCK: {
        int want=(k==TB_CHEVRON)?FLY_OVERFLOW:(k==TB_NET)?FLY_NET:(k==TB_VOL)?FLY_VOL:(k==TB_BAT)?FLY_BAT:FLY_CLOCK;
        int was=g_tb.fly; TbCloseAll();
        if(was!=want){
            g_tb.fly=want; g_tb.cal_off=0;
            if(want==FLY_VOL && !g_ac97_tried){ g_ac97_tried=true; if(!g_ac97_ok) ac97_init(); }   /* detect audio hardware once */
        }
        res.consumed=true; return res; }
    case TB_LANG:    TbCloseAll(); res.consumed=true; res.act=TBA_LANG; return res;
    case TB_DESKTOP: TbCloseAll(); res.consumed=true; TbShowDesktop(comp); return res;
    case TB_EMPTY:   TbCloseAll(); res.consumed=true; return res;
    default: break;
    }
    if(g_tb.fly) TbCloseAll();                                  /* click on the desktop closes a flyout */
    return res;
}

/* Right button pressed. Returns true if it was on the taskbar (consumed). */
static bool TbRightClick(Compositor& comp,Mouse& m){
    TbLayout L=TbCompute(comp); int idx; int k=TbHit(L,m.x,m.y,&idx);
    if(k==TB_NONE) return false;
    TbCloseAll();
    g_tb.menu_x=m.x; g_tb.menu_y=L.bar_y-6;
    if(k==TB_WIN){ g_tb.menu_win=true; g_tb.menu_comp=L.win_idx[idx]; }
    else if(k==TB_START||k==TB_PIN||k==TB_EMPTY||k==TB_LANG||k==TB_DESKTOP||k==TB_CLOCK){ g_tb.menu_bar=true; }
    return true;
}

/* Keep dragging the volume knob while the button is held. Returns true if it changed. */
static bool TbDrag(Compositor& comp,Mouse& m){
    if(!g_tb.drag_vol) return false;
    if(!m.left){ g_tb.drag_vol=false; return false; }
    TbLayout L=TbCompute(comp);
    TbSetVolumeFromX(TbSliderRect(TbFlyRect(L,FLY_VOL)),m.x);
    return true;
}

#endif
