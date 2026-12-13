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
};

#endif