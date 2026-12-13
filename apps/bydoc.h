/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef BYDOC_H
#define BYDOC_H
#include "../gui.h"
#include "../kernel/vfs.h"

/* BY-Doc — gerçek, çalışan bir zengin metin editörü (bkz.
 * lang/bydoc_format.h dosya başı yorumu: "Word'ün birebir aynısı" değil,
 * ama **kalın**, _altı çizili_ ve # Başlık biçimlendirmesi YAZARKEN CANLI
 * render edilen, dosyası sade/okunabilir metin olan gerçek bir editör).
 * Notepad/FireLightEditor ile aynı, kanıtlanmış metin-düzenleme desenini
 * (codepoints buffer + cursor_pos + scroll_y + VFS kaydet/aç) kullanır. */
class BYDoc : public Window {
public:
    static const int BUF_SIZE = 4096;
    unsigned int codepoints[BUF_SIZE];
    int  cursor_pos;
    int  scroll_y;
    int  vfs_node;
    bool modified;
    char filename[32];

    BYDoc();
    void DrawContent() override;
    void OnClickContent(int mx, int my) override;
    void KeyPressCP(unsigned int cp);
    void OpenVfsNode(int idx);
    void SaveToVfs();
private:
    int  CountLines();
    void GetLineCol(int& line, int& col);
    void RefreshTitle();
    void InsertAt(int pos, const char* text); /* buffer'ı pos'tan itibaren kaydırıp text'i ekler */
    int  LineStart(int pos); /* pos'un bulunduğu satırın başlangıç index'i */
};
#endif
