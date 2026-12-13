/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_MP4VIEWER_H
#define LIGHTOS_MP4VIEWER_H
#include "../gui.h"
#include "mp4.h"

class Mp4Viewer : public Window {
public:
    Mp4Info info;
    bool valid;
    char filename[40];
    Mp4Viewer();
    bool OpenVfsNode(int node);
    void DrawContent() override;
};

#endif
