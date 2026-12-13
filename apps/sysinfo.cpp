/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "sysinfo.h"
#include "../kernel/vfs.h"
#include "../lang.h"
#include "../kernel/clock.h"
#include "../drivers/ata.h"
#include "../kernel/pm/page_alloc.h"
#include "png.h"
#include "fsilogo_png.h" /* build/gen/ içinde, build.sh tarafından tools/png_to_header.py ile üretilir */

extern uint32_t mem_upper_kb;
extern uint32_t ram_total_kb;
extern uint32_t mem_lower_kb;
extern uint32_t screen_w, screen_h;

static void si_cpuid(uint32_t leaf,uint32_t subleaf,uint32_t& a,uint32_t& b,uint32_t& c,uint32_t& d){
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(leaf),"c"(subleaf));
}
static void si_cpu_name(char* out){
    uint32_t a,b,c,d;si_cpuid(0x80000000u,0,a,b,c,d);
    if(a>=0x80000004u){
        uint32_t* dst=(uint32_t*)out;
        for(uint32_t leaf=0x80000002u;leaf<=0x80000004u;leaf++){
            si_cpuid(leaf,0,a,b,c,d);*dst++=a;*dst++=b;*dst++=c;*dst++=d;
        }
        out[48]=0;
        int lead=0;while(out[lead]==' ')lead++;
        if(lead)for(int i=0;i<=48-lead;i++)out[i]=out[i+lead];
        int end=47;while(end>=0&&out[end]==' ')out[end--]=0;
    }else{
        si_cpuid(0,0,a,b,c,d);
        uint32_t v[3]={b,d,c};char* p=out;
        for(int i=0;i<3;i++)for(int j=0;j<4;j++)*p++=(char)(v[i]>>(j*8));
        *p=0;
    }
}

static void si_int2s(int v, char* buf){
    if(v==0){buf[0]='0';buf[1]=0;return;}
    char t[12];int i=0;
    while(v>0){t[i++]='0'+v%10;v/=10;}
    int j=0;for(int k=i-1;k>=0;k--)buf[j++]=t[k];buf[j]=0;
}
static void si_cat(char* d,const char* a,const char* b){
    int i=0;while(a[i]){d[i]=a[i];i++;}
    int j=0;while(b[j]){d[i+j]=b[j];j++;}d[i+j]=0;
}

SysInfo::SysInfo():Window("System Information",50,35,660,480){}

/* ── Logo alanı ──
 * assets/fsilogo.png build zamanında bulunduysa fsilogo_png.h
 * FSILOGO_PNG_AVAILABLE'ı 1 yapar ve gerçek baytları içerir; o zaman burada
 * gerçekten decode edilip çiziliyor (apps/png.h, imageviewer'ın kullandığı
 * aynı decoder). Dosya henüz yoksa (FSILOGO_PNG_AVAILABLE==0), kutunun
 * kendisini ve ne yapılması gerektiğini gösteren bir yer tutucu çiziyoruz —
 * sahte bir logo çizmek yerine dürüstçe "henüz yok" diyor. */
static void DrawLogoArea(int lx,int ly,int lw,int lh){
    DrawRect(lx,ly,lw,lh,0x10141C);
    DrawRectBorder(lx,ly,lw,lh,0x304050);
#if FSILOGO_PNG_AVAILABLE
    static bool tried=false, ok=false;
    static uint32_t iw=0,ih=0;
    static uint32_t* ipx=nullptr;
    if(!tried){
        tried=true;
        ok=png_decode(fsilogo_png_bytes,fsilogo_png_len,iw,ih,ipx);
    }
    if(ok && ipx && iw>0 && ih>0){
        /* en-boy oranını koruyarak kutuya sığdır (nearest-neighbor) */
        int avail_w=lw-8, avail_h=lh-8;
        int dw=avail_w, dh=(int)((uint64_t)ih*dw/iw);
        if(dh>avail_h){ dh=avail_h; dw=(int)((uint64_t)iw*dh/ih); }
        int ox=lx+(lw-dw)/2, oy=ly+(lh-dh)/2;
        for(int py=0;py<dh;py++){
            uint32_t sy=(uint32_t)((uint64_t)py*ih/dh);
            for(int px=0;px<dw;px++){
                uint32_t sx=(uint32_t)((uint64_t)px*iw/dw);
                /* ipx[] artık 0xAARRGGBB (gerçek alfa) — kutunun koyu zemin
                 * rengine (0x10141C, yukarıda zaten çizildi) doğru harmanlanır,
                 * sabit beyaza değil. */
                PutPixelAlpha(ox+px,oy+py,ipx[sy*iw+sx]);
            }
        }
        return;
    }
#endif
    DrawString(lx+10,ly+lh/2-14,"fsilogo.png",0x5878A0);
    DrawString(lx+10,ly+lh/2,"not installed yet",0x405068);
    DrawString(lx+10,ly+lh/2+14,"(drop into assets/,",0x384860);
    DrawString(lx+10,ly+lh/2+26,"rebuild)",0x384860);
}

void SysInfo::DrawBar(int bx,int by,int bw,int bh,int pct,uint32_t col){
    DrawRect(bx,by,bw,bh,0x202020);
    DrawRectBorder(bx,by,bw,bh,0x505050);
    int filled=bw*pct/100; if(filled>bw)filled=bw;
    DrawGradientH(bx,by,filled,bh,col,BrightColor(col,130));
}

void SysInfo::DrawContent(){
    DrawGradientV(x+2,y+26,w-4,h-28,0x0C0C18,0x181828);

    /* ─ Başlık ─ */
    DrawString(x+12,y+34,"Lightvien Wave - Hardware Information",0x80C0FF);
    DrawRect(x+8,y+47,w-16,1,0x304060);

    int lx=x+14,ly=y+54,lh=20;
    auto row=[&](const char* label,const char* val,uint32_t vc=0xDDEEFF){
        DrawString(lx,ly,label,0x7090B0);
        DrawString(lx+140,ly,val,vc);
        ly+=lh;
    };

    /* Actual processor identification from CPUID. */
    uint32_t a,b,c,d;si_cpuid(0,0,a,b,c,d);
    char cpu[52];si_cpu_name(cpu);
    cpu[42]=0;
    row("Processor:",cpu,0xAAFFAA);
    char vendor[13];uint32_t vv[3]={b,d,c};int vp=0;
    for(int i=0;i<3;i++)for(int j=0;j<4;j++)vendor[vp++]=(char)(vv[i]>>(j*8));vendor[12]=0;
    row("CPU vendor:",vendor,0xAAFFAA);
    si_cpuid(1,0,a,b,c,d);
    const char* arch=(d&(1u<<26))?"x86-64 (SSE2)":"x86 (no SSE2)";
    row("CPU features:",arch,0xAAFFAA);

    /* RAM */
    /* ram_total_kb comes from the firmware memory map. (The old Multiboot mem_upper field only
     * counts RAM that is contiguous from 1 MiB, so on UEFI machines and VMs it can be tiny.) */
    uint32_t total_mb=ram_total_kb/1024u;
    uint32_t usable_mb=page_allocator_total_count()/256u;           /* 256 frames per MiB */
    char ram_s[20]; si_int2s((int)total_mb,ram_s);
    char ram_full[48]; si_cat(ram_full,ram_s," MB detected");
    if(total_mb>usable_mb+usable_mb/10+16){                          /* RAM above 4 GiB is not used yet */
        char us[16]; si_int2s((int)usable_mb,us);
        int n=0; while(ram_full[n]) n++;
        const char* a=", "; for(int i=0;a[i];i++) ram_full[n++]=a[i];
        for(int i=0;us[i];i++) ram_full[n++]=us[i];
        const char* b=" MB usable"; for(int i=0;b[i];i++) ram_full[n++]=b[i];
        ram_full[n]=0;
    }
    row("RAM:",ram_full,0xAAFFAA);

    /* Gerçek, canlı bellek takibi — kernel/pm/page_alloc.c zaten bir bitmap
     * ile her sayfa çerçevesini izliyordu (page_allocator_free_count()),
     * ama bu bilgi daha önce hiç buraya bağlanmamıştı (bu satır eskiden
     * sabit "not tracked" yazıyordu). page_allocator_total_count() artık
     * init sırasında serbest bırakılan toplam çerçeve sayısını da
     * saklıyor, böylece gerçek bir kullanım yüzdesi hesaplanabiliyor. */
    uint32_t total_frames=page_allocator_total_count();
    uint32_t free_frames_now=page_allocator_free_count();
    uint32_t used_frames=(total_frames>free_frames_now)?(total_frames-free_frames_now):0;
    int mem_pct = total_frames? (int)((uint64_t)used_frames*100u/total_frames) : 0;
    uint32_t used_kb=used_frames*4u, total_kb2=total_frames*4u;
    char u_s[16],t_s[16]; si_int2s((int)(used_kb/1024u),u_s); si_int2s((int)(total_kb2/1024u),t_s);
    char mem_full[48]; int mp=0;
    for(int i=0;u_s[i];i++) mem_full[mp++]=u_s[i];
    const char* sep=" MB / "; for(int i=0;sep[i];i++) mem_full[mp++]=sep[i];
    for(int i=0;t_s[i];i++) mem_full[mp++]=t_s[i];
    const char* sep2=" MB used"; for(int i=0;sep2[i];i++) mem_full[mp++]=sep2[i];
    mem_full[mp]=0;
    row("Memory use:",mem_full,0xAAFFAA);
    DrawBar(lx+140,ly,220,10,mem_pct,mem_pct>85?0xDD5544:(mem_pct>60?0xDDAA44:0x44AA66));
    ly+=14;

    /* Video */
    char res_s[24];
    char ws[8],hs[8];
    si_int2s((int)screen_w,ws); si_int2s((int)screen_h,hs);
    int p=0;
    while(ws[p]){ res_s[p]=ws[p]; p++; }
    res_s[p++]='x';
    int q=0; while(hs[q]) res_s[p++]=hs[q++];
    res_s[p++]=' '; res_s[p++]='3'; res_s[p++]='2'; res_s[p++]='b'; res_s[p++]='p'; res_s[p++]='p'; res_s[p]=0;
    row("Display:",res_s,0xAAFFAA);
    { extern char g_usb_status[96]; row("USB:",g_usb_status,0xAAFFAA); }
    row("Framebuffer:","Active kernel framebuffer",0xDDEEFF);

    /* Disk */
    row("Storage:",g_disk.present?"LightDisk image (CandleFS)":"CandleFS unavailable",0xDDEEFF);
    int vfs_files=0;
    extern VFS g_vfs;
    for(int i=0;i<g_vfs.node_count;i++) if(g_vfs.nodes[i].used) vfs_files++;
    char fc[8]; si_int2s(vfs_files,fc);
    char ff[16]; si_cat(ff,fc," nodes");
    row("VFS entries:",ff,0xDDEEFF);

    /* Saat */
    DrawRect(x+8,ly+2,w-16,1,0x304060);
    ly+=8;
    RtcTime t=rtc_get();
    char time_s[12],date_s[14];
    char h2[3],m2[3],s2[3];
    rtc_2d(t.hour,h2);rtc_2d(t.min,m2);rtc_2d(t.sec,s2);
    int tp=0;
    for(int i=0;h2[i];i++)time_s[tp++]=h2[i]; time_s[tp++]=':';
    for(int i=0;m2[i];i++)time_s[tp++]=m2[i]; time_s[tp++]=':';
    for(int i=0;s2[i];i++)time_s[tp++]=s2[i]; time_s[tp]=0;

    char d2[3],mo2[3],yr_s[6];
    rtc_2d(t.day,d2); rtc_2d(t.month,mo2);
    si_int2s(t.year,yr_s);
    int dp=0;
    for(int i=0;d2[i];i++)date_s[dp++]=d2[i]; date_s[dp++]='.';
    for(int i=0;mo2[i];i++)date_s[dp++]=mo2[i]; date_s[dp++]='.';
    for(int i=0;yr_s[i];i++)date_s[dp++]=yr_s[i]; date_s[dp]=0;

    row("System Time:",time_s,0xFFCC44);
    row("System Date:",date_s,0xFFCC44);

    /* OS bilgisi */
    DrawRect(x+8,ly+2,w-16,1,0x304060); ly+=8;
    row("OS:","Lightvien Wave",0xFFAA44);
    row("Kernel:","LightCore 3.2",0xDDEEFF);
    row("Architecture:","x86-64 kernel",0xDDEEFF);

    /* Sağ taraftaki boş alan: logo (bkz. dosya başındaki DrawLogoArea) */
    DrawLogoArea(x+w-180,y+54,164,200);

    /* Telif hakkı satırı: pencerenin en altında, ortalanmış */
    static const char* kCopyright="Copyright \xC2\xA9 2026 exaspot\xE2\x84\xA2 LightOS\xE2\x84\xA2.  All Rights Reserved.";
    int clen=0; for(const char* c=kCopyright;*c;c++) if(((unsigned char)*c&0xC0)!=0x80) clen++;
    DrawRect(x+8,y+h-24,w-16,1,0x304060);
    DrawString(x+(w-clen*9)/2,y+h-17,kCopyright,0x7C94B8);
}

void SysInfo::UpdateLang(){ SetTitle("System Information"); }
