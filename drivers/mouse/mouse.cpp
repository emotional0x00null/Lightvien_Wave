/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "mouse.h"
#include "../../shared.h"

Mouse::Mouse() {
    x = SW / 2;
    y = SH / 2;
    left = right = middle = has_moved = false;
    cycle = 0;
    packet[0] = packet[1] = packet[2] = 0;
}

void Mouse::Feed(uint8_t data) {
    switch(cycle) {
        case 0:
            // PS/2 paket senkronizasyonu: Bit 3 her zaman 1 olmalıdır.
            if (!(data & 0x08)) return;
            packet[0] = data;
            cycle = 1;
            break;

        case 1:
            packet[1] = data;
            cycle = 2;
            break;

        case 2: {
            packet[2] = data;
            cycle = 0;

            // X veya Y Overflow biti varsa paketi çöp say
            if (packet[0] & 0xC0) return;

            // PS/2 8-bit işaretli delta değerleri (Sign Extension dökümü)
            int dx = (int8_t)packet[1];
            int dy = (int8_t)packet[2];

            // Tatlı bir ivmelendirme (Acceleration) mantığı:
            // Hızlı çekişlerde çarpanı artırarak lag hissini sıfırlıyoruz.
            int abs_dx = dx < 0 ? -dx : dx;
            int abs_dy = dy < 0 ? -dy : dy;

            if (abs_dx > 6) dx = (dx * 16) / 10; // %60 ivme
            if (abs_dy > 6) dy = (dy * 16) / 10;

            x += dx;
            y -= dy; // PS/2'de Y ekseni yukarı pozitif, ekranda aşağı doğru artar

            // Ekran sınırlarına hapsetme
            if (x < 0)        x = 0;
            if (y < 0)        y = 0;
            if (x >= (int)SW) x = SW - 1;
            if (y >= (int)SH) y = SH - 1;

            // Buton durumları
            left   = (packet[0] & 0x01) != 0;
            right  = (packet[0] & 0x02) != 0;
            middle = (packet[0] & 0x04) != 0;

            has_moved = true;
            break;
        }
    }
}

void Mouse::FeedUsb(uint8_t buttons, int dx, int dy) {
    int abs_dx = dx < 0 ? -dx : dx;
    int abs_dy = dy < 0 ? -dy : dy;
    if (abs_dx > 6) dx = (dx * 16) / 10;
    if (abs_dy > 6) dy = (dy * 16) / 10;
    x += dx;
    y += dy;
    if (x < 0)        x = 0;
    if (y < 0)        y = 0;
    if (x >= (int)SW) x = SW - 1;
    if (y >= (int)SH) y = SH - 1;
    left   = (buttons & 0x01) != 0;
    right  = (buttons & 0x02) != 0;
    middle = (buttons & 0x04) != 0;
    has_moved = true;
}

void Mouse::FeedUsbAbs(uint8_t buttons, int nx, int ny) {
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;
    if (nx >= (int)SW) nx = SW - 1;
    if (ny >= (int)SH) ny = SH - 1;
    if (nx != x || ny != y) has_moved = true;
    x = nx; y = ny;
    left   = (buttons & 0x01) != 0;
    right  = (buttons & 0x02) != 0;
    middle = (buttons & 0x04) != 0;
}
