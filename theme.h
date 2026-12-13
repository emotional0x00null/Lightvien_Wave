/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef THEME_H
#define THEME_H
#include <stdint.h>

enum ThemeID { THEME_LUNA=0, THEME_ICE=1, THEME_AMBER=2 };
extern ThemeID g_theme;

struct ThemePalette {
    uint32_t title_foc_top,title_foc_bot,title_foc_shine,title_foc_text;
    uint32_t title_unf_top,title_unf_bot,title_unf_text;
    uint32_t win_frame_foc,win_frame_unf;
    uint32_t win_body,win_content;
    uint32_t btn_close_top,btn_close_bot;
    uint32_t btn_min_top,btn_min_bot;
    uint32_t taskbar_top,taskbar_bot,taskbar_line;
    uint32_t start_top,start_bot,start_hover_top,start_hover_bot;
    uint32_t desk_top,desk_bot;
    bool     ice_glass; /* başlık çubuğunda cam efekti */
    bool     modern_ui; /* düz koyu pencere çerçevesi ve kontroller */
};

static const ThemePalette THEMES[3] = {
/* Lightvien Modern — koyu, düz yüzeyler ve mavi vurgu */
{
    0x182233,0x182233,0x182233,0xEDF3FF,
    0x242D3A,0x242D3A,0xC4CEDD,
    0x5B8CFF,0x303A49,
    0x111722,0x171F2C,
    0xF06470,0xD84B5A,
    0xE7B84F,0xC89535,
    0x151C29,0x0D121B,0x5B8CFF,
    0x3975F6,0x285DD7,0x5489FF,0x3975F6,
    0x202B40,0x111824,
    false,true
},
/* ColdIceBar */
{
    0xC0D8F0,0xE0F0FF,0xFFFFFF,0x1A3A5C,
    0xD8E8F4,0xECF4FC,0x7090A8,
    0x88B8D8,0xB0C8D8,
    0xECF4FC,0xF8FBFF,
    0xFF9090,0xCC3030,
    0xFFE080,0xCCAA00,
    0xC8E0F0,0xA0C4E0,0xFFFFFF,
    0x7AB8DC,0x5090B8,0x90CCEC,0x6EB0DC,
    0xC0DCF0,0xE0F0FF,
    true,false
},
/* Amber Dark */
{
    0xFF9248,0xCC6A28,0xFFB878,0x1A0800,
    0x8A5A00,0x5A3A00,0x202020,
    0xCC6A28,0x6A3A10,
    0x1A0F00,0xFDF6EA,
    0xCC4400,0x882200,
    0x8A5A00,0x4A3000,
    0x1A0F00,0x0D0700,0x4A2800,
    0xFF9248,0xCC6A28,0xFFB878,0xFF9248,
    0x0D0700,0x080400,
    false,false
},
};

static inline const ThemePalette& TP(){ return THEMES[(int)g_theme]; }
#endif

/* ── Amber Dark Tema ── */
/* Sıcak turuncu-amber, koyu arka plan */
