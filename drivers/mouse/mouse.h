/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef MOUSE_H
#define MOUSE_H

#include <stdint.h>

class Mouse {
public:
    int     x, y;
    bool    left, right, middle, has_moved;
    uint8_t cycle;
    uint8_t packet[3];

    Mouse();
    void Feed(uint8_t data);
    /* USB HID boot-protocol report: buttons bit0=left bit1=right bit2=middle, dx/dy signed,
     * +dy is DOWN (unlike PS/2). Same acceleration and clamping as the PS/2 path. */
    void FeedUsb(uint8_t buttons,int dx,int dy);
    /* Absolute pointer (USB tablet, VM mouse): x/y are screen coordinates. */
    void FeedUsbAbs(uint8_t buttons,int x,int y);
};

#endif