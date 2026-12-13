/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef LINUXCONSOLE_APP_H
#define LINUXCONSOLE_APP_H
/* apps/linuxconsole.h — shows what Linux programs write to stdout/stderr (see kernel/linux/linux_abi.h). */
#include "../gui.h"
#include "../theme.h"

struct LinuxConsole : public Window {
    uint32_t seen;    /* g_lcon_head value already shown */
    LinuxConsole():Window("Linux",160,120,560,340){ seen=0; }
    void DrawContent() override {
        DrawRect(x+2,y+26,w-4,h-28,0x0C1018);
        /* collect the last lines that fit */
        const int cw=9, ch=18, cols=(w-12)/cw, rows=(h-36)/ch;
        uint32_t total=g_lcon_head, avail=total<sizeof g_lcon?total:sizeof g_lcon;
        /* walk back to find the start of the last `rows` visual lines */
        int lines=0; uint32_t start=total-avail; uint32_t i=total; int col=0;
        /* count visual lines from the end */
        uint32_t idx=total;
        while(idx>start && lines<rows){
            idx--; char c=g_lcon[idx%sizeof g_lcon];
            if(c=='\n' && idx!=total-1) lines++;
        }
        start=idx; if(lines>=rows && start<total) start++;
        int row=0; col=0; i=start;
        char b[2]={0,0};
        for(;i<total&&row<rows;i++){
            char c=g_lcon[i%sizeof g_lcon];
            if(c=='\n'){ row++; col=0; continue; }
            if(c=='\r') { col=0; continue; }
            if(c<32||c>126) c='?';
            if(col>=cols){ row++; col=0; if(row>=rows) break; }
            b[0]=c; DrawString(x+6+col*cw,y+32+row*ch,b,0xC8E8C8); col++;
        }
        seen=total;
    }
};
#endif
