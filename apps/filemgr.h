/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef FILEMGR_H
#define FILEMGR_H
#include "../gui.h"
#include "../kernel/vfs.h"
#include "../kernel/iso9660.h"

class FileMgr : public Window {
public:
    int  cwd;           /* current working directory (VFS node idx) */
    int  selected;      /* seçili child indeksi (0-based), -1=yok */
    int  scroll;        /* kaydırma ofseti */
    bool rename_mode;
    int  open_request_node;  /* -1 ya da notepadde açılacak VFS node */   /* ad değiştirme aktif mi */
    bool audio_pick_mode;
    int  audio_open_request_node;
    char rename_buf[VFS_NAME_LEN];
    int  rename_cursor;

    FileMgr();
    void DrawContent()  override;
    void OnClickContent(int mx, int my) override;
    void UpdateLang();
    void KeyPress(char c);

    /* Toolbar butonları */
    void DoNewFolder();
    void DoNewFile();
    void DoDelete();
    void DoBack();
    bool PollCd();             /* returns true when the disc state changed (redraw needed) */

    /* CD/DVD browsing (ISO 9660) */
    bool in_cd; bool cd_inited; uint32_t cd_last_poll, cd_gen;
    IsoEntry iso_list[160]; int iso_n, iso_sel, iso_scroll, iso_depth;
    uint32_t iso_st_ext[16], iso_st_size[16]; char iso_path[96];
    void CdEnter(); void CdLoad(uint32_t ext,uint32_t size); void CdUp();

private:
    void DrawSidebar();
    void DrawToolbar();
    void DrawFileList();
    void DrawDrives();
    void DrawIso();
    void DrawStatusBar();
    void DrawFileIcon(int fx, int fy, bool is_dir, bool sel, bool hov);
    void DrawBreadcrumb();
    void BuildPath(int node_idx, char* buf, int buf_size);
    int  GetChild(int nth); /* nth görünür child'ı döndür */
};
#endif
