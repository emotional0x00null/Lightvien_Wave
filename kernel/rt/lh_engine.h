/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
/* C interface between the kernel (LightSurf) and the litehtml-based layout engine. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Drawing / IO callbacks supplied by the kernel. Colors are 0xRRGGBB. */
struct LhOps {
    int  (*text_w)(const char* s, int size, int bold);               /* pixel width */
    int  (*font_h)(int size, int bold);                              /* line height */
    void (*text)(int x,int y,const char* s,int size,int bold,uint32_t color,int underline);
    void (*rect)(int x,int y,int w,int h,uint32_t color);
    void (*set_clip)(int x,int y,int w,int h);
    int  (*load_img)(const char* url,const char* base);              /* image id (>0) or 0 */
    int  (*img_size)(int id,int* w,int* h);
    void (*img)(int id,int x,int y,int w,int h);
    int  (*fetch)(const char* url,const char* base,char* out,int cap,char* newbase,int ncap); /* css text length or <0 */
    void (*log)(const char* s);
};
struct LhPage;
LhPage* lh_open(const char* html,const char* base_url,int width,int view_h,const LhOps* ops);
int     lh_height(LhPage*);
int     lh_relayout(LhPage*,int width,int view_h);
void    lh_draw(LhPage*,int ox,int oy,int scroll_y,int view_w,int view_h);
const char* lh_click(LhPage*,int x,int y);       /* document coords; returns href or 0 */
const char* lh_title(LhPage*);
void    lh_close(LhPage*);
unsigned long rt_heap_used(void);
unsigned long rt_boot_used(void);
void lh_run_ctors(void);
int  lh_selftest(const LhOps* ops);
#ifdef __cplusplus
}
#endif
