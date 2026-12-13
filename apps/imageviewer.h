/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_IMAGEVIEWER_H
#define LIGHTOS_IMAGEVIEWER_H
#include "../gui.h"

class ImageViewer : public Window {
public:
    uint32_t image_w,image_h;
    uint32_t* pixels;
    bool image_ok;
    char status[56];
    ImageViewer();
    bool OpenVfsNode(int node);
    void DrawContent() override;
};

#endif
