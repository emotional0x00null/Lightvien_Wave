/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef FIRELIGHT_EDITOR_H
#define FIRELIGHT_EDITOR_H
#include "../gui.h"
#include "../kernel/vfs.h"

/* FireLightEditor — FireLight (.usra) kaynak dosyaları için built-in kod
 * editörü. Notepad ile aynı metin-düzenleme desenini kullanır (bkz.
 * apps/notepad.h/.cpp), üstüne bir "Run" düğmesi ekler. Run, derleme/
 * çalıştırmayı KENDİSİ yapmaz — kaynağı run_source'a kopyalayıp
 * run_requested'ı kaldırır; gerçek derleme+çalıştırma shell.cpp'nin ana
 * döngüsünde, FireLightRunner (GUI tipi) ve Terminal (Terminal tipi) ile
 * aynı merkezi noktada olur (bkz. shell.cpp FireLight_RunSource). */
class FireLightEditor : public Window {
public:
    static const int BUF_SIZE = 4096;
    unsigned int codepoints[BUF_SIZE];
    int  cursor_pos;
    int  scroll_y;
    int  vfs_node;
    bool modified;
    char filename[32];

    bool run_requested;
    char run_source[BUF_SIZE];
    char run_status[48]; /* son çalıştırmanın kısa durumu, status bar'da gösterilir */

    /* "Ask Luigi" — Luigi AI'a FireLight sözdizimi hakkında bir soru
     * gönderme isteği. Editör Luigi'nin penceresine doğrudan erişemiyor
     * (ayrı bir statik örnek), bu yüzden run_requested ile aynı "iste, ana
     * döngü yerine getirsin" düzenini kullanıyor. */
    bool ask_luigi_requested;

    FireLightEditor();
    void DrawContent() override;
    void OnClickContent(int mx, int my) override;
    void KeyPressCP(unsigned int cp);
    void OpenVfsNode(int idx);
    void SaveToVfs();
    void SetRunStatus(const char* s);
private:
    int CountLines();
    void GetLineCol(int& line, int& col);
    void RefreshTitle();
};
#endif
