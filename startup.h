/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef STARTUP_H
#define STARTUP_H
/*
 * startup.h — Lightvien sign-in + Developer Mode
 *
 * UEFI boot splash kernel handoff before the login UI.
 * Sign-in screen: press F4 five times for the Developer Mode prompt.
 *
 * Dev Mode aktifse:
 *   - Sistem dosyaları File Manager'da görünür
 *   - Reboot tetiklenir (Y seçilirse)
 */

#include "present.h"
#include "graphics.h"
#include "graphics.h"
#include "kernel/hal.h"
#include "kernel/acpi.h"

extern bool g_dev_mode;

static int t_strlen_su(const char* s){ int n=0; while(s[n]) n++; return n; }
static void ShowLoginScreen(); /* forward decl — RunStartup() sonunda çağrılır */

static void startup_outb(uint16_t p,uint8_t v){hal_outb(p,v);}
static uint8_t startup_inb(uint16_t p){return hal_inb(p);}

/* Büyük metin yardımcısı */

/* Basit sin/cos lookup (isin/icos) — 360 derece, 0-100 range */
static const int SU_SIN[60]={
     0, 10, 21, 31, 41, 50, 59, 67, 74, 81,
    86, 91, 95, 98,100,100,100, 98, 95, 91,
    86, 81, 74, 67, 59, 50, 41, 31, 21, 10,
     0,-10,-21,-31,-41,-50,-59,-67,-74,-81,
   -86,-91,-95,-98,-100,-100,-100,-98,-95,-91,
   -86,-81,-74,-67,-59,-50,-41,-31,-21,-10
};
static int su_isin(int deg){ return SU_SIN[((deg%360)+360)%360*60/360]; }
static int su_icos(int deg){ return -SU_SIN[((deg-90+360)%360)*60/360]; }

static void SU_Text(const char* msg,int bx,int by,int scale,uint32_t color){ DrawStringScaled(bx,by,msg,scale,color); }

static void SU_Wait(unsigned int n){
    for(volatile unsigned int i=0;i<n;i++) __asm__ volatile("nop");
}
static uint8_t SU_ScanKey();

/* First-boot hardware setup. The completed profile is stored in CandleFS so
 * later boots apply it without showing this wizard again. */
extern uint32_t mem_upper_kb, ram_total_kb, screen_w, screen_h;
extern uint32_t* backbuffer;
extern int g_kbd_layout, g_wallpaper, g_hardware_profile;
extern LangID g_lang;
extern ThemeID g_theme;
extern VFS g_vfs;
static const char* const SETUP_CONFIG_NAME="setup.cfg";

static int SU_ConfigValue(const char* data,const char* key,int fallback){
    int key_len=t_strlen_su(key);
    for(int i=0;data&&data[i];){
        int p=i,k=0;
        while(k<key_len&&data[p]==key[k]){p++;k++;}
        if(k==key_len&&data[p]=='='){
            p++;
            int value=0,found=0;
            while(data[p]>='0'&&data[p]<='9'){value=value*10+(data[p++]-'0');found=1;}
            if(found)return value;
        }
        while(data[i]&&data[i]!='\n')i++;
        if(data[i]=='\n')i++;
    }
    return fallback;
}

static int g_oobe_done=0;          /* setup.cfg: oobe_done=1 once the OOBE finished */
static bool g_su_has_disk=false;
extern char g_current_user[32];
static uint32_t g_oobe_pwhash=0;   /* 0 = no password; else salted FNV-1a (setup.cfg: pwhash=<8 hex>) */
static uint32_t SU_PwHash(const char* pw){
    uint32_t h=2166136261u; const char* salt="LV3$";
    for(int i=0;salt[i];i++){ h^=(uint8_t)salt[i]; h*=16777619u; }
    for(int i=0;pw[i];i++){ h^=(uint8_t)pw[i]; h*=16777619u; }
    return h?h:1u;
}
static char g_oobe_user[32]="";    /* account name chosen in the OOBE (setup.cfg: username=) */
void SaveUIPrefs();                /* shell.cpp */
static void DrawWallpaper();       /* wallpaper.h */

static void SU_ConfigString(const char* data,const char* key,char* out,int cap){
    int key_len=t_strlen_su(key); out[0]=0;
    for(int i=0;data&&data[i];){
        int p=i,k=0;
        while(k<key_len&&data[p]==key[k]){p++;k++;}
        if(k==key_len&&data[p]=='='){
            p++; int n=0;
            while(data[p]&&data[p]!='\n'&&n<cap-1) out[n++]=data[p++];
            out[n]=0; return;
        }
        while(data[i]&&data[i]!='\n')i++;
        if(data[i]=='\n')i++;
    }
}

static int SU_SetupDirectory(){
    int system=g_vfs.FindChild(0,"System");
    return system>=0?system:g_vfs.MkDir(0,"System");
}

static bool SU_LoadSetup(){
    int system=SU_SetupDirectory();
    if(system<0)return false;
    int cfg=g_vfs.FindChild(system,SETUP_CONFIG_NAME);
    if(cfg<0||!g_vfs.nodes[cfg].used||g_vfs.nodes[cfg].type!=VFS_FILE)return false;
    const char* data=g_vfs.GetData(cfg);
    if(!data||SU_ConfigValue(data,"setup_complete",0)!=1)return false;
    g_kbd_layout=SU_ConfigValue(data,"language",1)==1?1:0;
    g_lang=g_kbd_layout?LANG_TR:LANG_EN;
    g_hardware_profile=SU_ConfigValue(data,"profile",1);
    if(g_hardware_profile<0||g_hardware_profile>2)g_hardware_profile=1;
    g_wallpaper=SU_ConfigValue(data,"wallpaper",g_hardware_profile==2?4:(g_hardware_profile==1?2:0));
    if(g_wallpaper<0||g_wallpaper>5)g_wallpaper=0;
    g_theme=THEME_LUNA;
    g_oobe_done=SU_ConfigValue(data,"oobe_done",0)==1?1:0;
    SU_ConfigString(data,"username",g_oobe_user,32);
    { char hx[16]; SU_ConfigString(data,"pwhash",hx,16); uint32_t v=0;
      for(int i=0;hx[i];i++){ char c=hx[i]; int d=(c>='0'&&c<='9')?c-'0':(c>='a'&&c<='f')?c-'a'+10:0; v=(v<<4)|d; }
      g_oobe_pwhash=v; }
    return true;
}

static void SU_AppendInt(char* out,int& pos,int value){
    char digits[12]; int n=0;
    if(value<0){out[pos++]='-';value=-value;}
    do{digits[n++]=(char)('0'+value%10);value/=10;}while(value&&n<11);
    while(n)out[pos++]=digits[--n];
}

static bool SU_SaveSetup(bool has_disk,int language,int profile,int wallpaper,int oobe_done=0,const char* username="",uint32_t pwhash=0){
    int system=SU_SetupDirectory();
    if(system<0)return false;
    int cfg=g_vfs.FindChild(system,SETUP_CONFIG_NAME);
    if(cfg<0)cfg=g_vfs.MkFile(system,SETUP_CONFIG_NAME,"");
    if(cfg<0)return false;
    char text[192]; int p=0;
    const char* prefix="setup_complete=1\nlanguage=";
    for(int i=0;prefix[i];i++)text[p++]=prefix[i];
    SU_AppendInt(text,p,language);
    const char* middle="\nprofile=";
    for(int i=0;middle[i];i++)text[p++]=middle[i];
    SU_AppendInt(text,p,profile);
    const char* tail="\nwallpaper=";
    for(int i=0;tail[i];i++)text[p++]=tail[i];
    SU_AppendInt(text,p,wallpaper);
    const char* ob="\noobe_done="; for(int i=0;ob[i];i++)text[p++]=ob[i];
    SU_AppendInt(text,p,oobe_done?1:0);
    const char* un="\nusername="; for(int i=0;un[i];i++)text[p++]=un[i];
    for(int i=0;username[i]&&i<24;i++)text[p++]=username[i];
    if(pwhash){
        const char* pk="\npwhash="; for(int i=0;pk[i];i++)text[p++]=pk[i];
        for(int sh=28;sh>=0;sh-=4) text[p++]="0123456789abcdef"[(pwhash>>sh)&15];
    }
    text[p++]='\n';
    text[p]=0;
    if(!g_vfs.WriteFile(cfg,text))return false;
    return has_disk&&vfs_save();
}

static void SU_BlitVisible(uint32_t vw,uint32_t vh){ (void)vw;(void)vh; PresentBackbuffer(); }

static int SU_DetectProfile(uint32_t ram_mb,uint32_t width,uint32_t height){
    if(ram_mb<512||width<800||height<600)return 0; /* compact */
    if(ram_mb>=2048&&width>=1024&&height>=768)return 2; /* enhanced */
    return 1; /* balanced */
}

static void RunFirstBootSetup(bool has_disk){
    const uint32_t vw=(screen_w<SW?screen_w:SW), vh=(screen_h<SH?screen_h:SH);
    const uint32_t ram_mb=ram_total_kb?ram_total_kb/1024:256;
    const int profile=SU_DetectProfile(ram_mb,screen_w,screen_h);
    const char* cpu="Unknown";
    char vendor[13]="Unknown     "; vendor[12]=0;
    uint32_t a=0,b=0,c=0,d=0;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"0"(0));
    (void)a;
    const uint32_t words[]={b,d,c};
    for(int w=0;w<3;w++)for(int j=0;j<4;j++)vendor[w*4+j]=(char)(words[w]>>(j*8));
    vendor[12]=0;cpu=vendor;
    int language=1,step=0;
    bool setup_saved=false;
    const int card_w=(vw>760?720:(int)vw-32), card_h=(vh>600?390:(int)vh-48);
    const int cx=((int)vw-card_w)/2,cy=((int)vh-card_h)/2;
    bool done=false;
    while(!done){
        for(uint32_t row=0;row<vh;row++)
            DrawRect(0,(int)row,(int)vw,1,LerpColor(0x07522E,0x16894C,row,vh));
        DrawRect(cx,cy,card_w,card_h,0xF2F3EE);
        DrawRectBorder(cx,cy,card_w,card_h,0x063D24);
        DrawGradientV(cx+1,cy+1,card_w-2,54,0x168C4D,0x0C6939);
        SU_Text("Lightvien Wave Setup",cx+24,cy+18,2,0xFFFFFF);
        SU_Text("Preparing Lightvien Wave for this computer",cx+24,cy+70,1,0x305540);
        DrawRect(cx+24,cy+91,card_w-48,1,0xAAB9AA);
        const int inner_x=cx+30, inner_y=cy+112;
        if(step==0){
            SU_Text("Welcome to Lightvien Wave",inner_x,inner_y,2,0x145A31);
            SU_Text("Setup will detect this computer and choose",inner_x,inner_y+42,1,0x304038);
            SU_Text("a suitable visual profile automatically.",inner_x,inner_y+58,1,0x304038);
            SU_Text("Your files and hardware profile stay in lightos.img.",inner_x,inner_y+91,1,0x304038);
        }else if(step==1){
            SU_Text("Hardware detected",inner_x,inner_y,2,0x145A31);
            SU_Text("CPU:",inner_x,inner_y+42,1,0x304038); SU_Text(cpu,inner_x+72,inner_y+42,1,0x183820);
            SU_Text("Memory:",inner_x,inner_y+66,1,0x304038);
            char mem[12];int mp=0;SU_AppendInt(mem,mp,(int)ram_mb);mem[mp]=0;
            SU_Text(mem,inner_x+72,inner_y+66,1,0x183820);
            SU_Text("MB",inner_x+72+mp*9,inner_y+66,1,0x183820);
            SU_Text("Display:",inner_x,inner_y+90,1,0x304038);
            char dims[24];int dp=0;SU_AppendInt(dims,dp,(int)screen_w);dims[dp++]='x';SU_AppendInt(dims,dp,(int)screen_h);dims[dp]=0;
            SU_Text(dims,inner_x+72,inner_y+90,1,0x183820);
            SU_Text("Disk:",inner_x,inner_y+114,1,0x304038);
            SU_Text(has_disk?"ATA drive detected":"No ATA drive detected",inner_x+72,inner_y+114,1,has_disk?0x146030:0x905020);
            SU_Text("The setup uses this information to tune the desktop.",inner_x,inner_y+151,1,0x304038);
        }else if(step==2){
            SU_Text("Choose your keyboard and language",inner_x,inner_y,2,0x145A31);
            const bool tr=(language==1);
            DrawGradientV(inner_x,inner_y+48,250,46,tr?0x248B4C:0xD9E2D8,tr?0x176D3B:0xC8D4C8);
            DrawRectBorder(inner_x,inner_y+48,250,46,tr?0x0B542B:0x809080);
            SU_Text("Turkish (TR-Q)",inner_x+18,inner_y+65,1,tr?0xFFFFFF:0x304038);
            DrawGradientV(inner_x+270,inner_y+48,250,46,!tr?0x248B4C:0xD9E2D8,!tr?0x176D3B:0xC8D4C8);
            DrawRectBorder(inner_x+270,inner_y+48,250,46,!tr?0x0B542B:0x809080);
            SU_Text("English (US)",inner_x+288,inner_y+65,1,!tr?0xFFFFFF:0x304038);
            const char* profile_name=profile==0?"Compact (low-memory)":(profile==1?"Balanced":"Enhanced visuals");
            SU_Text("Automatic hardware profile:",inner_x,inner_y+125,1,0x304038);
            SU_Text(profile_name,inner_x+224,inner_y+125,1,0x145A31);
            SU_Text("Left / Right changes language. Enter applies setup.",inner_x,inner_y+165,1,0x506050);
        }else{
            SU_Text("Setup complete",inner_x,inner_y,2,0x145A31);
            if(setup_saved){
                SU_Text("Hardware profile saved to the Lightvien image.",inner_x,inner_y+45,1,0x304038);
                SU_Text("Lightvien will restart now to begin the",inner_x,inner_y+61,1,0x304038);
                SU_Text("out-of-box experience.",inner_x,inner_y+77,1,0x304038);
            }else{
                SU_Text("No writable ATA disk was found.",inner_x,inner_y+45,1,0x905020);
                SU_Text("Setup will appear again the next time you boot.",inner_x,inner_y+61,1,0x905020);
                SU_Text("Continuing without restarting.",inner_x,inner_y+77,1,0x905020);
            }
            SU_Text(setup_saved?"Press Enter to restart.":"Press Enter to continue.",inner_x,inner_y+112,1,0x145A31);
        }
        DrawRect(cx+24,cy+card_h-74,card_w-48,1,0xAAB9AA);
        for(int i=0;i<4;i++)DrawRect(cx+24+i*20,cy+card_h-58,14,5,i<=step?0x178348:0xB8C4B8);
        SU_Text(step==3?(setup_saved?"Enter: restart":"Enter: continue"):"Enter: next",cx+24,cy+card_h-35,1,0x145A31);
        SU_BlitVisible(vw,vh);
        SU_Wait(180000u);
        uint8_t sc=SU_ScanKey();
        if(step==2&&(sc==0x4B||sc==0x4D))language=1-language;
        else if(sc==0x1C){
            if(step<2)step++;
            else if(step==2){
                language=language?1:0;
                g_kbd_layout=language;g_lang=language?LANG_TR:LANG_EN;
                g_hardware_profile=profile;g_theme=THEME_LUNA;
                g_wallpaper=profile==2?4:(profile==1?2:0);
                setup_saved=SU_SaveSetup(has_disk,language,profile,g_wallpaper);
                step=3;
            }else done=true;
        }
    }
    if(setup_saved){
        /* Disk found and profile stored: restart so the OOBE runs on a clean boot.
         * (No disk -> no restart; the OOBE then runs in this session.) */
        for(uint32_t row=0;row<vh;row++) DrawRect(0,(int)row,(int)vw,1,LerpColor(0x07522E,0x16894C,row,vh));
        SU_Text("Restarting...",(int)vw/2-6*9*2,(int)vh/2-8,2,0xFFFFFF);
        SU_BlitVisible(vw,vh);
        SU_Wait(2000000u);
        acpi_restart();
    }
}

static void EnsureFirstBootSetup(bool has_disk){
    g_su_has_disk=has_disk;
    if(!SU_LoadSetup()){
        RunFirstBootSetup(has_disk);
        return;
    }
    /* Re-evaluate the automatic profile if the image was moved to another PC. */
    uint32_t ram_mb=ram_total_kb?ram_total_kb/1024:256;
    g_hardware_profile=SU_DetectProfile(ram_mb,screen_w,screen_h);
    g_wallpaper=g_hardware_profile==2?4:(g_hardware_profile==1?2:0);
}

/* Klavye tarama (polling — IRQ olmadan) */
extern "C" void su_usb_poll();   /* shell.cpp: polls the xHCI controller (USB keyboard) */
extern "C" int  su_kbd_pop();    /* ring3.h: scan code from the IRQ1/USB ring buffer, or -1 */
static uint8_t SU_ScanKey(){
    /* IRQ1 now fills the ring buffer from the very start of boot (so a PS/2 key is never
     * stolen by the ISR) and the USB keyboard pushes into the same buffer. */
    su_usb_poll();
    int sc=su_kbd_pop();
    return sc<0?0:(uint8_t)sc;
}

/* Developer Mode onay ekranı */
static bool ShowDevModePrompt(){
    extern uint32_t* vram;
    extern uint32_t  screen_pitch;

    /* Ekranı siyah + koyu mavi çerçeve */
    for(int row=0;row<(int)SH;row++)
        DrawRect(0,row,SW,1,LerpColor(0x000000,0x000820,row,SH));

    /* Çerçeve */
    int bx=80,by=150,bw=640,bh=260;
    DrawGradientV(bx,by,bw,bh,0x0A0A20,0x101830);
    DrawRectBorder(bx,by,bw,bh,0xFF8800);
    DrawRectBorder(bx+2,by+2,bw-4,bh-4,0x804400);

    /* Uyarı ikon */
    SU_Text("!",bx+bw/2-8,by+18,3,0xFF8800);

    /* Başlık */
    SU_Text("DEVELOPER MODE",bx+70,by+60,2,0xFF8800);

    /* Alt çizgi */
    DrawRect(bx+20,by+82,bw-40,1,0xFF8800);

    /* Soru */
    SU_Text("Are you sure for opening",bx+55,by+96,1,0xDDDDDD);
    SU_Text("DEVELOPER MODE?",bx+115,by+112,1,0xFFCC44);

    /* Seçenekler */
    DrawGradientV(bx+60,by+145,120,30,0x204010,0x102008);
    DrawRectBorder(bx+60,by+145,120,30,0x44AA22);
    SU_Text("[Y] Yes",bx+80,by+154,1,0x88FF44);

    DrawGradientV(bx+bw-180,by+145,120,30,0x200808,0x100404);
    DrawRectBorder(bx+bw-180,by+145,120,30,0xAA2222);
    SU_Text("[N] No",bx+bw-162,by+154,1,0xFF8844);

    /* Uyarılar */
    DrawRect(bx+20,by+190,bw-40,1,0x443300);
    SU_Text("WARNING: System files will be",bx+130,by+202,1,0xFF6600);
    SU_Text("visible. Use with caution.",bx+155,by+216,1,0xFF6600);

    /* Geri sayım */
    char countdown_msg[]="Auto-cancel in: 10 seconds";

    /* Ekrana bas */
    { PresentBackbuffer(); }

    /* RTC ile tam 10 saniye geri sayım */
    auto rtc_s2 = []()->uint8_t{
        uint8_t v;
        __asm__ volatile("outb %0,%1"::"a"((uint8_t)0x00),"Nd"((uint16_t)0x70));
        __asm__ volatile("inb %1,%0":"=a"(v):"Nd"((uint16_t)0x71));
        return (uint8_t)((v>>4)*10+(v&0xF));
    };
    uint8_t p_start = rtc_s2();
    int last_shown  = -1;

    while(1){
        uint8_t now2 = rtc_s2();
        int diff2 = (int)now2 - (int)p_start;
        if(diff2 < 0) diff2 += 60;
        int remaining = 10 - diff2;
        if(remaining < 0) return false; /* timeout */

        /* Saniye değişince ekranı güncelle */
        if(remaining != last_shown){
            last_shown = remaining;
            countdown_msg[16]='0'+remaining/10;
            countdown_msg[17]='0'+remaining%10;
            DrawRect(bx+20,by+238,bw-40,14,0x0A0A20);
            SU_Text(countdown_msg,bx+120,by+240,1,0x8888AA);
            /* Geri sayım bar */
            int bar_w2 = remaining * (bw-40) / 10;
            DrawRect(bx+20,by+252,bw-40,4,0x0A0A20);
            if(bar_w2>0) DrawGradientH(bx+20,by+252,bar_w2,4,0xFF8800,0xFFCC44);
            { PresentBackbuffer(); }
        }

        /* Tuş denetle */
        uint8_t sc=SU_ScanKey();
        if(sc==0x15) return true;  /* Y */
        if(sc==0x31) return false; /* N */
        SU_Wait(50000u);
    }
    return false;
}

/* ── Boot log: prints the real kernel/driver state to the screen, line
 * by line ── kernel_main() (kernel/init.c) already brought up hardware
 * (memory, framebuffer, IDT, PIC); start_shell() already ran ACPI and disk
 * init before reaching this point (acpi_ensure_init(), disk_init(),
 * vfs_load()). This just reads those real results (disk_ok, fs_loaded) and
 * the real global state (screen_w/h, mem_upper_kb,
 * page_allocator_free_count()) and shows them line by line — not made-up
 * placeholder text, but what actually happened during this boot. */
#include "kernel/pm/page_alloc.h"

struct SU_BootLine{ char text[64]; bool ok; };

static void SU_FormatBootLines(SU_BootLine* lines,int& n,bool disk_ok,bool fs_loaded){
    n=0;
    auto copy=[&](const char* s,bool ok){
        int i=0; while(s[i]&&i<63){ lines[n].text[i]=s[i]; i++; }
        lines[n].text[i]=0; lines[n].ok=ok; n++;
    };
    char buf[64]; int p;

    copy("Kernel initialized (IDT, PIC, paging)",true);

    p=0;
    { const char* a="Memory manager: "; for(int i=0;a[i];i++)buf[p++]=a[i]; }
    SU_AppendInt(buf,p,(int)(ram_total_kb/1024));
    { const char* a=" MB RAM, "; for(int i=0;a[i];i++)buf[p++]=a[i]; }
    SU_AppendInt(buf,p,(int)page_allocator_free_count());
    { const char* a=" free pages"; for(int i=0;a[i];i++)buf[p++]=a[i]; }
    buf[p]=0; copy(buf,true);

    p=0;
    { const char* a="Graphics: "; for(int i=0;a[i];i++)buf[p++]=a[i]; }
    SU_AppendInt(buf,p,(int)screen_w);
    buf[p++]='x';
    SU_AppendInt(buf,p,(int)screen_h);
    { const char* a=" 32-bit framebuffer"; for(int i=0;a[i];i++)buf[p++]=a[i]; }
    buf[p]=0; copy(buf,true);

    copy("ACPI power management ready",true);

    copy(disk_ok?"ATA disk found":"ATA disk not found (in-memory VFS)",disk_ok);

    if(disk_ok)
        copy(fs_loaded?"CandleFS: existing filesystem loaded"
                      :"CandleFS: new filesystem created",true);

    copy("Starting desktop environment",true);
}

static void SU_DrawBootLog(SU_BootLine* lines,int shown,int total){
    for(int row=0;row<(int)SH;row++)
        DrawRect(0,row,SW,1,LerpColor(0x05070C,0x0E141E,row,SH));

    SU_Text("Lightvien Wave",SW/2-14*9*2/2,SH/2-200,2,0x80C8FF); /* 14 char, 9*scale advance/char */

    int y=SH/2-140;
    for(int i=0;i<shown;i++){
        uint32_t tag_col = lines[i].ok?0x3DDC84:0xE05C5C;
        SU_Text(lines[i].ok?"[ OK ]":"[FAIL]",SW/2-220,y,1,tag_col);
        SU_Text(lines[i].text,SW/2-220+70,y,1,0xC8D2DC);
        y+=22;
    }
    if(shown<total){
        /* basit "yukleniyor" spinner karakteri, son satırın altında */
        static const char spin[4]={'|','/','-','\\'};
        char s[2]={spin[(shown*7)%4],0};
        SU_Text(s,SW/2-220,y,1,0x6C7A8C);
    }

    SU_BlitVisible(screen_w,screen_h);
}

/* ── Boot animasyonu ──────────────────────────────────────────────────────
 * Eskiden gerçek başlatma bittikten SONRA, sahte spin-wait'lerle (9M + 18M
 * döngü) ~birkaç saniye "boot log" gösteriliyordu. Şimdi animasyon yalnızca
 * gerçek başlatma adımları sürerken görünür: her adımın başında yeniden çizilir
 * (BootAnimStage) ve son adım biter bitmez giriş ekranına geçilir — hiçbir
 * yapay bekleme yok. Çizim: parlayan "Lightvien" yazısı (assets/bootlogo.h),
 * anti-aliased kuyruklu nokta döndürücü ve gerçek adım sayısına bağlı ilerleme çubuğu. */
#include "assets/bootlogo.h"
static const int BA_TOTAL=6;
static int g_ba_stage=0, g_ba_spin=0;
static void BootAnimDraw(const char* label){
    for(int row=0;row<(int)SH;row++)
        DrawRect(0,row,SW,1,LerpColor(0x010204,0x0B1019,row,SH));
    /* hafif spot ışığı */
    for(int j=0;j<260;j++) FillSpanA(SW/2-(60+j/2),j,(60+j/2)*2,0x8FA8D0,(260-j)/32);

    int lx=SW/2-BOOTLOGO_PW/2, ly=SH/2-BOOTLOGO_PH-24;
    for(int j=0;j<BOOTLOGO_PH;j++) for(int i=0;i<BOOTLOGO_PW;i++){
        const unsigned char* px=&bootlogo_px[(j*BOOTLOGO_PW+i)*2];
        if(px[0]) BlendRGB(lx+i,ly+j,0xFFC070,(px[0]*150)>>8);       /* sıcak parıltı */
        if(px[1]) BlendRGB(lx+i,ly+j,0xFFFAEE,px[1]);                 /* yazı */
    }
    SU_Text("Wave",SW/2-4*9/2,ly+BOOTLOGO_PH-30,1,0x8FA0BC);

    /* kuyruklu nokta döndürücü */
    static const int DX[12]={0,10,17,20,17,10,0,-10,-17,-20,-17,-10};
    static const int DY[12]={-20,-17,-10,0,10,17,20,17,10,0,-10,-17};
    int cx=SW/2, cy=SH/2+62;
    for(int k=0;k<12;k++){
        int behind=((g_ba_spin-k)%12+12)%12;
        int lvl=256-behind*21; if(lvl<20) lvl=20;
        uint32_t c=LerpColor(0x2A3A55,0xFFF2D8,lvl,256);
        DrawDiscAA(cx+DX[k],cy+DY[k],2+(lvl>150?1:0),c,255);
    }
    /* gerçek adımlara bağlı ilerleme çubuğu */
    int bw=240, bx=SW/2-bw/2, by=SH/2+110;
    RoundRectFillA(bx,by,bw,4,2,0xFFFFFF,28);
    int fw=bw*g_ba_stage/BA_TOTAL; if(fw>0) RoundRectFillA(bx,by,fw<4?4:fw,4,2,0xFFD9A0,255);
    if(label) SU_Text(label,SW/2-(int)(t_strlen_su(label))*9/2,by+16,1,0x7C8AA0);
    SU_BlitVisible(screen_w,screen_h);
}
/* Her gerçek başlatma adımının başında çağrılır. */
static void BootAnimStage(const char* label){
    if(g_ba_stage<BA_TOTAL) g_ba_stage++;
    g_ba_spin=(g_ba_spin+2)%12;
    BootAnimDraw(label);
#ifdef LIGHTOS_BOOTANIM_HOLD   /* geliştirme: animasyonu incelemek için her adımı yapay olarak uzat (varsayılan KAPALI) */
    SU_Wait(400000000u);
#endif
}
/* Uzun süren bir adımın içinden çağrılabilir: yalnızca döndürücüyü ilerletir. */
static void BootAnimTick(){ g_ba_spin=(g_ba_spin+1)%12; BootAnimDraw(0); }


/* ───────────── Out-of-box experience ─────────────
 * Runs once after the setup wizard's restart (or directly after setup when
 * no disk could store it). Welcome -> account name -> wallpaper -> done. */
static bool OOBE_TR(){ return g_lang==LANG_TR; }
static const char* OT(const char* en,const char* tr){ return OOBE_TR()?tr:en; }
static int OOBE_Center(const char* s,int scale){ return (int)SW/2-t_strlen_su(s)*9*scale/2; }
static char OOBE_Char(uint8_t sc){
    static const char row1[]="qwertyuiop", row2[]="asdfghjkl", row3[]="zxcvbnm", dig[]="1234567890";
    if(sc>=0x10&&sc<=0x19) return row1[sc-0x10];
    if(sc>=0x1E&&sc<=0x26) return row2[sc-0x1E];
    if(sc>=0x2C&&sc<=0x32) return row3[sc-0x2C];
    if(sc>=0x02&&sc<=0x0B) return dig[sc-0x02];
    if(sc==0x39) return ' ';
    return 0;
}
static void OOBE_Blit(){ PresentBackbuffer(); }
static void OOBE_Backdrop(int t){
    for(int row=0;row<(int)SH;row++) DrawRect(0,row,SW,1,LerpColor(0x0A1A2C,0x1F5A8C,row,SH));
    /* slowly drifting soft discs */
    for(int i=0;i<4;i++){
        int cx=(int)SW*(15+i*25)/100+su_isin(t*2+i*90)/4, cy=(int)SH*(30+((i*37)%40))/100+su_icos(t*2+i*70)/5;
        DrawDiscAA(cx,cy,90+i*30,0x4FA3E0,14);
    }
}
static void OOBE_Dots(int step,int n){
    int x0=(int)SW/2-(n*22)/2;
    for(int i=0;i<n;i++) RoundRectFillA(x0+i*22,(int)SH-54,i==step?16:8,8,4,i<=step?0xFFFFFF:0x7FA0C0,i==step?255:150);
}

static void RunOOBE(){
    if(g_oobe_done) return;
    static const int wps[5]={0,1,2,4,5};
    int wi=0; for(int q=0;q<5;q++) if(wps[q]==g_wallpaper) wi=q;
    char name[20]; int nlen=0; name[0]=0;
    for(int i=0;g_oobe_user[i]&&i<16;i++){ name[nlen++]=g_oobe_user[i]; } name[nlen]=0;
    int step=0; uint32_t t=0; bool done=false;
    char pw[20]; int pwlen=0; pw[0]=0; char pw1[20]; int pstage=0; bool pw_bad=false;
    const int STEPS=5;
    while(!done){
        t++;
        if(step==3){
            g_wallpaper=wps[wi]; DrawWallpaper();
        } else OOBE_Backdrop((int)t);
        int fade=(int)(t<20?t*255/20:255);   /* gentle fade-in on each step change */
        (void)fade;
        if(step==0){
            const char* hi=OT("Hello","Merhaba");
            SU_Text(hi,OOBE_Center(hi,6),(int)SH/2-120,6,0xFFFFFF);
            const char* w=OT("Welcome to Lightvien Wave","Lightvien Wave'e hos geldiniz");
            SU_Text(w,OOBE_Center(w,2),(int)SH/2-30,2,0xCFE6FA);
            const char* w2=OT("Let's set things up in a few quick steps.","Birkac hizli adimda her seyi ayarlayalim.");
            SU_Text(w2,OOBE_Center(w2,1),(int)SH/2+20,1,0x9CC0E0);
            const char* k=OT("Press Enter to begin","Baslamak icin Enter'a basin");
            /* language picker: reflects (and can change) the language chosen in setup */
            for(int i=0;i<2;i++){
                bool on=(i==1)==OOBE_TR();
                int bx=(int)SW/2-130+i*140;
                RoundRectFillA(bx,(int)SH/2+66,120,30,15,0xFFFFFF,on?200:36);
                RoundRectBorderA(bx,(int)SH/2+66,120,30,15,0xFFFFFF,on?255:110);
                const char* ln=i==0?"English":"Turkce";
                SU_Text(ln,bx+60-t_strlen_su(ln)*9/2,(int)SH/2+75,1,on?0x0A2A4A:0xDDEEFF);
            }
            const char* lh=OT("Left / Right: language","Sol / Sag: dil");
            SU_Text(lh,OOBE_Center(lh,1),(int)SH/2+104,1,0x7FA6C8);
            RoundRectFillA(OOBE_Center(k,1)-18,(int)SH/2+130,t_strlen_su(k)*9+36,34,17,0xFFFFFF,40);
            SU_Text(k,OOBE_Center(k,1),(int)SH/2+142,1,0xFFFFFF);
        }else if(step==1){
            const char* h=OT("Who will use this computer?","Bu bilgisayari kim kullanacak?");
            SU_Text(h,OOBE_Center(h,2),(int)SH/2-130,2,0xFFFFFF);
            /* avatar */
            DrawDiscAA((int)SW/2,(int)SH/2-50,34,0x4A90E2,255);
            DrawDiscAA((int)SW/2,(int)SH/2-58,11,0xFFFFFF,235);
            RoundRectFillA((int)SW/2-19,(int)SH/2-42,38,16,8,0xFFFFFF,235);
            int bw=320,bx=(int)SW/2-bw/2,by=(int)SH/2+10;
            RoundRectFillA(bx,by,bw,40,10,0xFFFFFF,36);
            RoundRectBorderA(bx,by,bw,40,10,0xFFFFFF,150);
            if(nlen>0) SU_Text(name,bx+16,by+13,2,0xFFFFFF);
            else SU_Text(OT("Your name","Adiniz"),bx+16,by+16,1,0x8FB0D0);
            if(((t/4)&1)==0) DrawRect(bx+16+nlen*18+2,by+10,2,20,0xFFFFFF);
            const char* hint=OT("Type a name, then press Enter","Bir ad yazin, sonra Enter'a basin");
            SU_Text(hint,OOBE_Center(hint,1),by+64,1,0x9CC0E0);
        }else if(step==2){
            const char* h=pstage==0?OT("Protect your account","Hesabinizi koruyun"):OT("Type it again","Tekrar yazin");
            SU_Text(h,OOBE_Center(h,2),(int)SH/2-130,2,0xFFFFFF);
            /* lock icon */
            RoundRectBorderA((int)SW/2-12,(int)SH/2-84,24,24,10,0xFFFFFF,235);
            RoundRectFillA((int)SW/2-20,(int)SH/2-66,40,30,6,0x4A90E2,255);
            DrawDiscAA((int)SW/2,(int)SH/2-52,4,0xFFFFFF,235);
            int bw=320,bx=(int)SW/2-bw/2,by=(int)SH/2+10;
            RoundRectFillA(bx,by,bw,40,10,0xFFFFFF,36);
            RoundRectBorderA(bx,by,bw,40,10,0xFFFFFF,150);
            if(pwlen>0){ for(int i=0;i<pwlen;i++) DrawDiscAA(bx+24+i*18,by+20,5,0xFFFFFF,255); }
            else SU_Text(OT("Password (optional)","Parola (istege bagli)"),bx+16,by+16,1,0x8FB0D0);
            if(((t/4)&1)==0) DrawRect(bx+16+pwlen*18+4,by+10,2,20,0xFFFFFF);
            const char* hint=pw_bad?OT("Passwords did not match - try again","Parolalar uyusmadi - tekrar deneyin")
                :(pstage==0?OT("Press Enter with an empty field to skip","Atlamak icin bos birakip Enter'a basin")
                           :OT("Enter to confirm","Onaylamak icin Enter"));
            SU_Text(hint,OOBE_Center(hint,1),by+64,1,pw_bad?0xFFB070:0x9CC0E0);
        }else if(step==3){
            /* wallpaper shows full screen; glass card with the choice */
            int cw=520,ch=150,cx=(int)SW/2-cw/2,cy=(int)SH-ch-90;
            DrawSoftShadow(cx,cy,cw,ch,0,8,18,110);
            RoundRectFillA(cx,cy,cw,ch,16,0x0C1624,175);
            RoundRectBorderA(cx,cy,cw,ch,16,0xFFFFFF,70);
            const char* h=OT("Pick a wallpaper","Bir duvar kagidi secin");
            SU_Text(h,OOBE_Center(h,2),cy+18,2,0xFFFFFF);
            static const char* nen[5]={"Classic","Dusk","Balanced","Aurora","Waterfall"};
            static const char* ntr[5]={"Klasik","Alacakaranlik","Dengeli","Aurora","Selale"};
            const char* nm=OOBE_TR()?ntr[wi]:nen[wi];
            SU_Text(nm,OOBE_Center(nm,2),cy+64,2,0x8FD0FF);
            SU_Text("<",cx+28,cy+66,2,0xFFFFFF); SU_Text(">",cx+cw-46,cy+66,2,0xFFFFFF);
            for(int i=0;i<5;i++) DrawDiscAA((int)SW/2-40+i*20,cy+104,i==wi?5:3,0xFFFFFF,i==wi?255:120);
            const char* k=OT("Left / Right: change   Enter: continue","Sol / Sag: degistir   Enter: devam");
            SU_Text(k,OOBE_Center(k,1),cy+122,1,0xA8C4DE);
        }else{
            const char* h=OT("You're all set","Her sey hazir");
            SU_Text(h,OOBE_Center(h,4),(int)SH/2-100,4,0xFFFFFF);
            DrawRingAA((int)SW/2,(int)SH/2+10,38*8,34*8,0x7FE0A0,255,0);
            for(int k=0;k<=8;k++) DrawDiscAA((int)SW/2-16+k*2,(int)SH/2+8+k*2,3,0x7FE0A0,255);      /* check mark */
            for(int k=1;k<=16;k++) DrawDiscAA((int)SW/2-1+k*2,(int)SH/2+24-k,3,0x7FE0A0,255);
            char line[48]; int lp=0;
            const char* pre=OT("Welcome, ","Hos geldin, ");
            for(int i=0;pre[i];i++) line[lp++]=pre[i];
            const char* nn=nlen?name:"Admin";
            for(int i=0;nn[i]&&lp<44;i++) line[lp++]=nn[i];
            line[lp++]='!'; line[lp]=0;
            SU_Text(line,OOBE_Center(line,2),(int)SH/2+72,2,0xCFE6FA);
            const char* k=OT("Press Enter to sign in","Giris yapmak icin Enter'a basin");
            SU_Text(k,OOBE_Center(k,1),(int)SH/2+120,1,0x9CC0E0);
        }
        if(step!=3) OOBE_Dots(step,STEPS);
        OOBE_Blit();
        SU_Wait(150000u);
        uint8_t sc=SU_ScanKey();
        if(!sc||sc>=0x80) continue;
        if(step==1){
            if(sc==0x0E){ if(nlen>0) name[--nlen]=0; continue; }
            char c=OOBE_Char(sc);
            if(c&&nlen<14){ if(nlen==0&&c>='a'&&c<='z') c=(char)(c-32); name[nlen++]=c; name[nlen]=0; continue; }
        }
        if(step==0&&(sc==0x4B||sc==0x4D)){
            g_lang=(sc==0x4D)?LANG_TR:LANG_EN; g_kbd_layout=(sc==0x4D)?1:0; continue;
        }
        if(step==2){
            if(sc==0x0E){ if(pwlen>0) pw[--pwlen]=0; continue; }
            char c=OOBE_Char(sc);
            if(c&&pwlen<16){ pw[pwlen++]=c; pw[pwlen]=0; pw_bad=false; continue; }
            if(sc==0x1C){
                if(pstage==0){
                    if(pwlen==0){ g_oobe_pwhash=0; step++; t=0; }
                    else { for(int i=0;i<=pwlen;i++) pw1[i]=pw[i]; pstage=1; pwlen=0; pw[0]=0; pw_bad=false; }
                }else{
                    bool same=true; int i=0; while(pw1[i]||pw[i]){ if(pw1[i]!=pw[i]){same=false;break;} i++; }
                    if(same){ g_oobe_pwhash=SU_PwHash(pw1); step++; t=0; }
                    else { pstage=0; pwlen=0; pw[0]=0; pw_bad=true; }
                }
            }
            continue;
        }
        if(step==3){
            if(sc==0x4B){ wi=(wi+4)%5; continue; }
            if(sc==0x4D){ wi=(wi+1)%5; continue; }
        }
        if(sc==0x1C){
            if(step<STEPS-1){ step++; t=0; }
            else done=true;
        }
    }
    if(!name[0]){ const char* d="Admin"; int i=0; while(d[i]){name[i]=d[i];i++;} name[i]=0; }
    for(int i=0;i<32;i++) g_oobe_user[i]=i<20?name[i]:0;
    g_wallpaper=wps[wi];
    g_oobe_done=1;
    SU_SaveSetup(g_su_has_disk,g_lang==LANG_TR?1:0,g_hardware_profile,g_wallpaper,1,g_oobe_user,g_oobe_pwhash);
    SaveUIPrefs();
}

/* Boot animasyonu zaten adımlar sırasında gösterildi; burada bekleme YOK. */
static void RunStartup(bool disk_ok,bool fs_loaded){
    (void)disk_ok; (void)fs_loaded;
    RunOOBE();
    ShowLoginScreen();
}

static void ShowLoginScreen(){
    extern uint32_t* vram;
    extern uint32_t  screen_pitch;
    extern char g_current_user[32];

    struct LoginUser{ const char* name; uint32_t col; };
    static LoginUser users[]={
        {"Admin", 0x4A90E2},
        {"Guest", 0x8896A4},
    };
    if(g_oobe_user[0]) users[0].name=g_oobe_user;
    const int N_USERS=2;
    int selected=0;
    int f4_count=0;
    bool pw_mode=false; char lpw[20]; int lpwlen=0; lpw[0]=0; bool pw_wrong=false;

    auto blit=[&](){ PresentBackbuffer(); };

    bool logged_in=false;
    while(!logged_in){
        /* Arkaplan — sakin, koyu gece-mavisi (Rain temasıyla da uyumlu bir dil) */
        for(int row=0;row<(int)SH;row++)
            DrawRect(0,row,SW,1,LerpColor(0x0A0E16,0x18202C,row,SH));

        SU_Text("Lightvien Wave",SW/2-14*9*3/2,SH/2-160,3,0x80C8FF); /* 14 char, 9*scale advance/char */
        SU_Text("Select a user to sign in",SW/2-12*9,SH/2-100,1,0x6C7A8C);

        int card_w=180, card_h=140, gap=30;
        int total_w=N_USERS*card_w+(N_USERS-1)*gap;
        int start_x=SW/2-total_w/2;
        int card_y=SH/2-40;

        for(int i=0;i<N_USERS;i++){
            int cx=start_x+i*(card_w+gap);
            bool sel=(i==selected);
            uint32_t bg = sel ? LerpColor(users[i].col,0x000000,25,100) : 0x1C2530;
            DrawRect(cx,card_y,card_w,card_h,bg);
            DrawRectBorder(cx,card_y,card_w,card_h,sel?users[i].col:0x2C3644);
            if(sel) DrawRectBorder(cx-2,card_y-2,card_w+4,card_h+4,LerpColor(users[i].col,0xFFFFFF,30,100));
            /* Basit avatar: renkli daire yerine kare+baş silueti */
            int ax=cx+card_w/2, ay=card_y+44;
            DrawRect(ax-20,ay-20,40,40,LerpColor(users[i].col,0x000000,10,100));
            DrawRect(ax-12,ay-12,24,24,users[i].col);
            SU_Text(users[i].name,cx+card_w/2-(int)(t_strlen_su(users[i].name))*9/2,card_y+card_h-30,1,
                sel?0xFFFFFF:0xAAB4C0);
        }

        if(pw_mode){
            int bw=260,bx=(int)SW/2-bw/2,by=card_y+card_h+26;
            RoundRectFillA(bx,by,bw,34,9,0xFFFFFF,30);
            RoundRectBorderA(bx,by,bw,34,9,pw_wrong?0xFF8060:0xFFFFFF,pw_wrong?230:140);
            for(int i=0;i<lpwlen;i++) DrawDiscAA(bx+20+i*16,by+17,4,0xFFFFFF,255);
            if(lpwlen==0) SU_Text(g_lang==LANG_TR?"Parola":"Password",bx+14,by+13,1,0x7C8CA0);
            const char* m=pw_wrong?(g_lang==LANG_TR?"Yanlis parola":"Wrong password"):(g_lang==LANG_TR?"Enter: giris   Esc: iptal":"Enter: sign in   Esc: cancel");
            SU_Text(m,(int)SW/2-t_strlen_su(m)*9/2,by+46,1,pw_wrong?0xFFB070:0x6C7A8C);
        }
        SU_Text("Left/Right: choose  Enter: sign in  F4 x5: Dev Mode",SW/2-27*9,SH-40,1,0x505C6C);
        if(f4_count>0){
            char hint[]="F4 presses: 0/5";
            hint[12]='0'+f4_count;
            SU_Text(hint,SW/2-7*9,SH-22,1,0x708090);
        }

        blit();
        SU_Wait(400000u);

        uint8_t sc=SU_ScanKey();
        auto sign_in=[&](){
            int i=0; while(users[selected].name[i]&&i<31){ g_current_user[i]=users[selected].name[i]; i++; }
            g_current_user[i]=0;
            logged_in=true;
        };
        if(pw_mode){
            if(!sc||sc>=0x80) continue;
            if(sc==0x01){ pw_mode=false; lpwlen=0; lpw[0]=0; pw_wrong=false; }
            else if(sc==0x0E){ if(lpwlen>0) lpw[--lpwlen]=0; pw_wrong=false; }
            else if(sc==0x1C){
                if(SU_PwHash(lpw)==g_oobe_pwhash) sign_in();
                else { pw_wrong=true; lpwlen=0; lpw[0]=0; }
            }else{
                char c=OOBE_Char(sc);
                if(c&&lpwlen<16){ lpw[lpwlen++]=c; lpw[lpwlen]=0; pw_wrong=false; }
            }
            continue;
        }
        if(sc==0x3E){
            if(++f4_count>=5){ g_dev_mode=ShowDevModePrompt(); f4_count=0; }
        }
        else if(sc==0x4B){ f4_count=0; selected=(selected-1+N_USERS)%N_USERS; } /* Left */
        else if(sc==0x4D){ f4_count=0; selected=(selected+1)%N_USERS; }    /* Right */
        else if(sc==0x1C){ /* Enter */
            f4_count=0;
            if(selected==0&&g_oobe_pwhash){ pw_mode=true; lpwlen=0; lpw[0]=0; pw_wrong=false; }
            else sign_in();
        }
    }
}

#endif
