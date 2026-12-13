/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "settings.h"
#include "../drivers/keyboard/keyboard.h"
#include "../kernel/wallpaper_ppm.h"
#include "../kernel/vfs.h"
extern void SaveUIPrefs(); /* shell.cpp'de tanımlı — tema/duvar kağıdını /System/prefs.cfg'ye kaydeder */

extern int g_kbd_layout;
extern int g_wallpaper;
extern LangID g_lang;
extern ThemeID g_theme;

Settings::Settings() : Window("",140,60,400,400){
    active_tab=0; kbd_selection=g_kbd_layout;
    theme_selection=(int)g_theme; wallpaper_selection=g_wallpaper; apply_pressed=false;
    new_username[0]=0; new_username_len=0; user_create_status[0]=0;
    UpdateLang();
}

void Settings::DrawTab(int tx,int ty,int tw,int th,const char* lbl,bool active){
    uint32_t tab_bg=TP().modern_ui
        ?(active?TP().win_content:TP().win_body)
        :(active?TP().win_content:0xD0CCC0);
    DrawGradientV(tx,ty,tw,th,tab_bg,TP().modern_ui?tab_bg:(active?0xECE9D8:0xC0BCB0));
    DrawRectBorder(tx,ty,tw,th,active?TP().win_frame_foc:(TP().modern_ui?TP().win_frame_unf:0x909088));
    if(active) DrawRect(tx+1,ty+th-1,tw-2,1,TP().win_content);
    int tw2=StringWidth(lbl);
    DrawString(tx+(tw-tw2)/2,ty+(th-8)/2,lbl,
        active?(TP().modern_ui?0xEDF3FF:TP().title_foc_top):(TP().modern_ui?0xB9C4D5:0x404038));
}

void Settings::DrawKeyboardTab(){
    int px=x+4,py=y+64,pw=w-8,ph=h-90;
    DrawGradientV(px,py,pw,ph,TP().win_content,TP().modern_ui?TP().win_content:0xECE9D8);
    DrawRectBorder(px,py,pw,ph,TP().win_frame_foc);

    /* Başlık şeridi */
    DrawGradientV(px+1,py+1,pw-2,22,TP().title_foc_top,TP().title_foc_bot);
    DrawString(px+8,py+7,"Keyboard Layout",TP().modern_ui?0xEDF3FF:TP().title_foc_text);

    int ox=px+16,oy=py+30;

    /* TR-Q */
    bool trSel=(kbd_selection==1);
    DrawRect(ox,oy+2,12,12,trSel?TP().title_foc_top:0xFFFFFF);
    DrawRectBorder(ox,oy+2,12,12,0x606070);
    if(trSel) DrawRect(ox+3,oy+5,6,5,0xFFFFFF);
    DrawString(ox+16,oy+3,"Turkish (TR-Q)",TP().modern_ui?0xE2E8F0:0x000000);
    if(trSel){
        DrawString(ox+16,oy+17,"  q w e r t y u \xC4\xB1 o p \xC4\x9F \xC3\xBC",TP().modern_ui?0x9FB2CC:0x204880);
        DrawString(ox+16,oy+29,"  a s d f g h j k l \xC5\x9F",TP().modern_ui?0x9FB2CC:0x204880);
        DrawString(ox+16,oy+41,"  z x c v b n m \xC3\xB6 \xC3\xA7",TP().modern_ui?0x9FB2CC:0x204880);
    }

    /* EN-US */
    oy=py+100;
    bool enSel=(kbd_selection==0);
    DrawRect(ox,oy+2,12,12,enSel?TP().title_foc_top:0xFFFFFF);
    DrawRectBorder(ox,oy+2,12,12,0x606070);
    if(enSel) DrawRect(ox+3,oy+5,6,5,0xFFFFFF);
    DrawString(ox+16,oy+3,"English (EN-US)",TP().modern_ui?0xE2E8F0:0x000000);
    if(enSel){
        DrawString(ox+16,oy+17,"  q w e r t y u i o p [ ]",TP().modern_ui?0x9FB2CC:0x204880);
        DrawString(ox+16,oy+29,"  a s d f g h j k l ; '",TP().modern_ui?0x9FB2CC:0x204880);
        DrawString(ox+16,oy+41,"  z x c v b n m , . /",TP().modern_ui?0x9FB2CC:0x204880);
    }

    /* Uygula */
    bool changed=(kbd_selection!=g_kbd_layout);
    uint32_t bc=changed?0x228822:0x888888;
    DrawButton3D(x+w-110,y+h-32,100,24,BrightColor(bc,110),DimColor(bc,88),
        "Apply",0xFFFFFF);
    if(!changed)
        DrawString(px+8,y+h-26,"Already applied.",TP().modern_ui?0x9FB2CC:0x606060);
}

void Settings::DrawThemeTab(){
    int px=x+4,py=y+64,pw=w-8,ph=h-90;
    DrawGradientV(px,py,pw,ph,TP().win_content,TP().modern_ui?TP().win_content:0xECE9D8);
    DrawRectBorder(px,py,pw,ph,TP().win_frame_foc);

    DrawGradientV(px+1,py+1,pw-2,22,TP().title_foc_top,TP().title_foc_bot);
    DrawString(px+8,py+7,"Visual Theme",TP().modern_ui?0xEDF3FF:TP().title_foc_text);

    /* Theme örnekleri */
    struct TInfo { const char* name; uint32_t top; uint32_t bot; bool ice; bool modern; };
    TInfo themes[]={
        {"Lightvien Modern",0x182233,0x182233,false,true},
        {"ColdIceBar",    0xC0D8F0,0xE0F0FF,true, false},
        {"Amber Dark",    0xFF9248,0xCC6A28,false,false},
    };

    int oy=py+30;
    for(int i=0;i<3;i++){
        bool sel=(theme_selection==i);
        /* Seçim çemberi */
        DrawRect(x+16,oy+8,12,12,sel?TP().title_foc_top:0xFFFFFF);
        DrawRectBorder(x+16,oy+8,12,12,0x606070);
        if(sel) DrawRect(x+19,oy+11,6,5,0xFFFFFF);

        /* Tema önizleme kutusu */
        int px2=x+36,py2=oy;
        DrawGradientV(px2,py2,pw-50,52,themes[i].modern?0x202B40:0xC8D8E8,
            themes[i].modern?0x111824:0xA0B8CC);     /* masaüstü */
        DrawGradientV(px2,py2,pw-50,16,themes[i].top,themes[i].bot); /* başlık */
        if(themes[i].ice)
            for(int li=2;li<14;li+=4)
                DrawRect(px2,py2+li,pw-50,2,LerpColor(themes[i].top,0xFFFFFF,35,100));
        DrawString(px2+4,py2+4,themes[i].name,
            themes[i].ice?0x1A3A5C:0xFFFFFF);
        /* Mini pencere gövdesi */
        DrawRect(px2+4,py2+17,pw-60,33,themes[i].modern?0x151C29:0xF0F0EC);
        DrawRectBorder(px2,py2,pw-50,52,sel?TP().win_frame_foc:(TP().modern_ui?TP().win_frame_unf:0x888888));
        if(sel) DrawRectBorder(px2-1,py2-1,pw-48,54,TP().win_frame_foc);

        DrawString(px2+pw-44,oy+22,themes[i].name,TP().modern_ui?0xC4CEDD:0x000000);
        oy+=68;
    }

    bool changed2=(theme_selection!=(int)g_theme);
    uint32_t bc2=changed2?0x228822:0x888888;
    DrawButton3D(x+w-110,y+h-32,100,24,BrightColor(bc2,110),DimColor(bc2,88),
        "Apply",0xFFFFFF);
}

void Settings::DrawContent(){
    /* Sekmeler */
    DrawGradientV(x+2,y+26,w-4,36,TP().modern_ui?TP().win_body:0xD8D4C8,
        TP().modern_ui?TP().win_body:0xC8C4B8);
    DrawRect(x+2,y+62,w-4,1,TP().win_frame_foc);
    DrawTab(x+6, y+30,80,32,"Keyboard",active_tab==0);
    DrawTab(x+90,y+30,64,32,"Theme",   active_tab==1);
    DrawTab(x+158,y+30,72,32,"Wallpaper",active_tab==2);
    DrawTab(x+234,y+30,60,32,"Users",  active_tab==3);
    if(active_tab==0) DrawKeyboardTab();
    else if(active_tab==1) DrawThemeTab();
    else if(active_tab==2) DrawWallpaperTab();
    else DrawUsersTab();
}

void Settings::DrawUsersTab(){
    int px=x+4,py=y+64,pw=w-8,ph=h-90;
    DrawGradientV(px,py,pw,ph,TP().win_content,TP().modern_ui?TP().win_content:0xECE9D8);
    DrawRectBorder(px,py,pw,ph,TP().win_frame_foc);
    DrawGradientV(px+1,py+1,pw-2,22,TP().title_foc_top,TP().title_foc_bot);
    DrawString(px+8,py+7,"Users",TP().modern_ui?0xEDF3FF:TP().title_foc_text);

    int oy=py+32;
    DrawString(px+10,oy,"New username:",TP().modern_ui?0xC4CEDD:0x303028);
    oy+=16;
    /* Metin giriş kutusu */
    DrawRect(px+10,oy,pw-100,18,0xFFFFFF);
    DrawRectBorder(px+10,oy,pw-100,18,0x707070);
    DrawString(px+14,oy+5,new_username,0x000000);
    /* Not: yanıp sönen bir imleç için gerçek bir zamanlayıcı/tick sayacı
     * henüz yok (bkz. kernel/sched.h'nin kooperatif scheduler'ı — timer
     * kesmesi sonraki adım), bu yüzden imleç sabit çiziliyor. */
    DrawRect(px+14+new_username_len*9,oy+3,2,12,0x000000);

    /* Create User düğmesi */
    bool can_create=(new_username_len>0);
    uint32_t bc=can_create?0x228822:0x888888;
    DrawButton3D(px+pw-82,oy-1,72,20,BrightColor(bc,110),DimColor(bc,88),"Create",0xFFFFFF);
    oy+=28;

    if(user_create_status[0]) DrawString(px+10,oy,user_create_status,0xDD8844);
    oy+=18;

    DrawRect(px+10,oy,pw-20,1,0x506070); oy+=10;
    DrawString(px+10,oy,"Existing users (Users/<name>):",TP().modern_ui?0x9FB2CC:0x606058);
    oy+=16;

    /* Gerçek VFS'ten canlı tarama — sahte/sabit bir liste değil */
    int users=g_vfs.FindChild(0,"Users");
    if(users>=0){
        for(int i=0;i<g_vfs.node_count && oy<py+ph-6;i++){
            if(!g_vfs.nodes[i].used) continue;
            if(g_vfs.nodes[i].parent!=users) continue;
            if(g_vfs.nodes[i].type!=VFS_DIR) continue;
            DrawString(px+18,oy,g_vfs.nodes[i].name,TP().modern_ui?0xE2E8F0:0x000000);
            oy+=14;
        }
    }
}

void Settings::OnClickContent(int mx,int my){
    /* Sekme */
    if(my>=y+30&&my<=y+62){
        if(mx>=x+6  &&mx<=x+86)  active_tab=0;
        if(mx>=x+90 &&mx<=x+154) active_tab=1;
        if(mx>=x+158&&mx<=x+230) active_tab=2;
        if(mx>=x+234&&mx<=x+294) active_tab=3;
        return;
    }
    int px=x+4,py=y+64;

    if(active_tab==0){
        int ox=px+16;
        if(mx>=ox&&mx<=ox+200&&my>=py+32&&my<=py+44) kbd_selection=1;
        if(mx>=ox&&mx<=ox+200&&my>=py+102&&my<=py+114) kbd_selection=0;
        /* Uygula */
        if(mx>=x+w-110&&mx<=x+w-10&&my>=y+h-32&&my<=y+h-8){
            g_kbd_layout=kbd_selection;
            g_lang=(g_kbd_layout==1)?LANG_TR:LANG_EN;
        }
    } else if(active_tab==2){
        int oy2=py+32;
        for(int i=0;i<6;i++){
            if(mx>=x+16&&mx<=x+16+w-50&&my>=oy2&&my<=oy2+34){wallpaper_selection=i;}
            oy2+=38;
        }
        if(mx>=x+w-110&&mx<=x+w-10&&my>=y+h-32&&my<=y+h-8){
            extern int g_wallpaper; g_wallpaper=wallpaper_selection;
            SaveUIPrefs();
        }
    } else if(active_tab==3){
        int oy=py+32+16; /* "New username:" satırının altındaki giriş kutusu */
        bool hit_create = (mx>=px+w-8-82 && mx<=px+w-8-82+72 && my>=oy-1 && my<=oy-1+20);
        if(hit_create && new_username_len>0){
            int users=g_vfs.FindChild(0,"Users");
            if(users<0){ user_create_status[0]=0; }
            else {
                int node=g_vfs.CreateUserHome(users,new_username);
                if(node>=0){
                    const char* msg="User created: "; int i=0;
                    while(msg[i]&&i<47){user_create_status[i]=msg[i];i++;}
                    int j=0; while(new_username[j]&&i<47){user_create_status[i++]=new_username[j++];}
                    user_create_status[i]=0;
                    new_username[0]=0; new_username_len=0;
                } else {
                    const char* msg="That username already exists.";
                    int i=0; while(msg[i]&&i<47){user_create_status[i]=msg[i];i++;} user_create_status[i]=0;
                }
            }
        }
    } else {
        /* Tema seçimi */
        int oy=py+30;
        for(int i=0;i<3;i++){
            if(mx>=x+16&&mx<=x+16+w-50&&my>=oy&&my<=oy+52){
                theme_selection=i;
            }
            oy+=68;
        }
        /* Uygula */
        if(mx>=x+w-110&&mx<=x+w-10&&my>=y+h-32&&my<=y+h-8){
            g_theme=(ThemeID)theme_selection;
            SaveUIPrefs();
        }
    }
}

void Settings::DrawWallpaperTab(){
    extern int g_wallpaper;
    int px=x+4,py=y+64,pw=w-8,ph=h-90;
    DrawGradientV(px,py,pw,ph,TP().win_content,TP().modern_ui?TP().win_content:0xECE9D8);
    DrawRectBorder(px,py,pw,ph,TP().win_frame_foc);
    DrawGradientV(px+1,py+1,pw-2,22,TP().title_foc_top,TP().title_foc_bot);
    DrawString(px+8,py+7,"Wallpaper",TP().modern_ui?0xEDF3FF:TP().title_foc_text);
    const char* names[]={"Luna Night","Dawn","Forest","Custom (photo)","Rain","Waterfall (animated)"};
    uint32_t cols[]={0x0A246A,0x8B1A6A,0x083018,0x404040,0x232C38,0x2A8FA0};
    int oy=py+32;
    for(int i=0;i<6;i++){
        bool sel=(wallpaper_selection==i);
        DrawRect(x+16,oy+8,12,12,sel?TP().title_foc_top:0xFFFFFF);
        DrawRectBorder(x+16,oy+8,12,12,0x606070);
        if(sel) DrawRect(x+19,oy+11,6,5,0xFFFFFF);
        /* Mini önizleme */
        int px2=x+36,pw2=pw-52,ph2=30;
        DrawGradientV(px2,oy,pw2,ph2,DimColor(cols[i],60),BrightColor(cols[i],80));
        DrawRectBorder(px2,oy,pw2,ph2,sel?TP().win_frame_foc:0x888888);
        DrawString(px2+6,oy+11,names[i],0xFFFFFF);
        oy+=38;
    }
    /* Custom (fotoğraf) seçiliyken, diskte gerçekten yüklenmiş bir PPM
     * olup olmadığını göster — aksi halde kullanıcı seçip "Apply"
     * dediğinde hiçbir görünür değişiklik olmaz (kod otomatik olarak
     * Luna Night'a düşer) ve bu bir bug gibi görünebilir. */
    if(wallpaper_selection==3){
        WallpaperPPMHeader hdr;
        bool has_ppm = wp_ppm_probe(hdr);
        DrawString(x+16,oy+4, has_ppm
            ? "Photo found on disk — Apply to use it."
            : "No photo installed yet. Use tools/install_wallpaper.py",
            (TP().modern_ui?(has_ppm?0x6ED6A0:0xF08080):(has_ppm?0x206020:0xA04040)));
    }
    bool ch=(wallpaper_selection!=g_wallpaper);
    uint32_t bc=ch?0x228822:0x888888;
    DrawButton3D(x+w-110,y+h-32,100,24,BrightColor(bc,110),DimColor(bc,88),"Apply",0xFFFFFF);
}

void Settings::KeyPressCP(unsigned int cp){
    if(active_tab!=3) return; /* sadece Users sekmesinde metin girişi aktif */
    if(cp=='\b'){
        if(new_username_len>0){ new_username_len--; new_username[new_username_len]=0; }
        return;
    }
    /* VFS isim alanı 32 byte (CFS_NAME_LEN); güvenli pay bırak */
    if(cp>=32 && cp<127 && new_username_len<23){
        new_username[new_username_len++]=(char)cp;
        new_username[new_username_len]=0;
    }
}

void Settings::UpdateLang(){
    SetTitle(g_lang==LANG_TR?"Ayarlar":"Settings");
}
