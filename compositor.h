/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef COMPOSITOR_H
#define COMPOSITOR_H

#include "gui.h"

static const int COMP_MAX = 48;

struct Compositor {
    Window*   stack[COMP_MAX];
    int       count;

    static const int SHADOW_OX   = 8;
    static const int SHADOW_OY   = 10;
    static const int SHADOW_BLUR = 7;

    Compositor() : count(0) {}

    void Add(Window* w) {
        if (count < COMP_MAX) stack[count++] = w;
    }

    void BringToFront(int idx) {
        if (idx < 0 || idx >= count || idx == count-1) return;
        Window* w = stack[idx];
        for (int i = idx; i < count-1; i++) stack[i] = stack[i+1];
        stack[count-1] = w;
    }

    int HitTest(int mx, int my) {
        for (int i = count-1; i >= 0; i--) {
            Window* w = stack[i];
            if (!w->visible || w->minimized || w->out_mode) continue;
            if (mx>=w->x && mx<=w->x+w->w && my>=w->y && my<=w->y+w->h)
                return i;
        }
        return -1;
    }

    /* Yumuşak gölge: bkz. graphics.h DrawSoftShadow (tek geçiş, blur'lu). */
    void DrawShadowFor(Window* w, bool focused = true) {
        DrawSoftShadow(w->x, w->y, w->w, w->h, 0, 7, 14, focused ? 92 : 58);
    }

    /* Pencere açılışı: fade-in + hafif yukarı kayma (süre tabanlı, kare hızından bağımsız). */
    void DrawOne(Window* w, bool focused) {
        if (w->out_mode) {                       /* kapanış / küçültme: fade-out + aşağı kayma */
            uint32_t el = ui_now_ms() - w->out_ms;
            if (el >= (uint32_t)Window::OUT_MS) {
                if (w->out_mode == 1) w->CloseNow(); else { w->minimized = true; w->out_mode = 0; }
                return;
            }
            g_ui_busy = true;
            int p = (int)(el * 256u / (uint32_t)Window::OUT_MS);    /* 0..256 */
            int pe = (p * p) >> 8;                                   /* ease-in */
            int maxs = (w->out_mode == 2) ? ((SH - 40 - w->y) * 2 / 5) : 14;
            if (maxs < 14) maxs = 14;
            int slide = (pe * maxs) >> 8;
            int rx = w->x - 30, ry = w->y - 16, rw = w->w + 60, rh = w->h + 16 + 60 + maxs;
            FadeBegin(g_fade_buf, rx, ry, rw, rh);
            int oy = w->y; w->y += slide;
            DrawShadowFor(w, focused);
            w->Draw(focused);
            w->y = oy;
            FadeEnd(g_fade_buf, rx, ry, rw, rh, 0, 256 - pe); /* çizilen pencere payı azalır */
            return;
        }
        int t = 256;
        if (w->opening) {
            uint32_t el = ui_now_ms() - w->open_ms;
            if (el >= (uint32_t)Window::OPEN_MS) w->opening = false;
            else { t = (int)(el * 256u / (uint32_t)Window::OPEN_MS); g_ui_busy = true; }
        }
        if (t >= 256) { DrawShadowFor(w, focused); w->Draw(focused); return; }

        int e     = Ease256Out(t);
        int slide = ((256 - e) * 14) >> 8;
        int rx = w->x - 30, ry = w->y - 16, rw = w->w + 60, rh = w->h + 16 + 60;
        FadeBegin(g_fade_buf, rx, ry, rw, rh);
        int oy = w->y; w->y += slide;
        DrawShadowFor(w, focused);
        w->Draw(focused);
        w->y = oy;
        FadeEnd(g_fade_buf, rx, ry, rw, rh, 0, e);
    }

    void Draw() {
        for (int i = 0; i < count; i++) {
            Window* w = stack[i];
            if (!w->visible || w->minimized) continue;
            DrawOne(w, i == count - 1);
        }
    }

    bool HandleClick(int mx, int my, bool press) {
        int hit = HitTest(mx, my);
        if (hit < 0) return false;
        if (press && hit != count-1) BringToFront(hit);
        return stack[count-1]->HandleClick(mx, my, press);
    }

    void UpdateDrag(int mx, int my, bool held) {
        for (int i = 0; i < count; i++)
            stack[i]->UpdateDrag(mx, my, held);
    }

    Window* Get(int i) {
        return (i >= 0 && i < count) ? stack[i] : 0;
    }
};

#endif
