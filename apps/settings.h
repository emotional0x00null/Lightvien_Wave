/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef SETTINGS_H
#define SETTINGS_H
#include "../gui.h"
#include "../lang.h"
#include "../theme.h"

class Settings : public Window {
public:
    int  active_tab;      /* 0=Keyboard, 1=Theme, 2=Wallpaper, 3=Users */
    int  kbd_selection;
    int  theme_selection;
    int  wallpaper_selection;
    bool apply_pressed;

    /* Users sekmesi: yeni kullanıcı adı için metin girişi + son işlem
     * durumu. Gerçek bir VFS dizini (Desktop/Documents/Downloads/Pictures/
     * Music/Personalized alt klasörleriyle) oluşturur — bkz.
     * kernel/vfs.h VFS::CreateUserHome(). */
    char new_username[24];
    int  new_username_len;
    char user_create_status[48];

    Settings();
    void DrawContent()  override;
    void OnClickContent(int mx,int my) override;
    void UpdateLang();
    void KeyPressCP(unsigned int cp);
private:
    void DrawTab(int tx,int ty,int tw,int th,const char* lbl,bool active);
    void DrawKeyboardTab();
    void DrawWallpaperTab();
    void DrawThemeTab();
    void DrawUsersTab();
};
#endif
