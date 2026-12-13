/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef PROCWINDOW_H
#define PROCWINDOW_H
/*
 * apps/procwindow.h — desktop window owned by a Ring 3 process
 * ============================================================================
 * The process draws into a pixel surface it owns (mapped in ITS address space by
 * SYS_WIN_CREATE). The kernel never lets the process touch the framebuffer; it
 * only blits that surface into the client area of a normal compositor Window, so
 * title bar, shadow, drag, resize, minimize, focus and the taskbar all behave
 * exactly like for the built-in apps.
 *
 * ProcWinHost owns a small pool of these windows and keeps them in sync with the
 * process table every GUI-loop iteration (create / destroy / route input).
 */
#include "../gui.h"
#include "../compositor.h"
#include "../kernel/proc.h"

struct ProcWindow : public Window {
    int pid;
    ProcWindow() : Window("",80,60,260,200), pid(-1) {}

    /* Surface pixels live in scattered physical frames (identity-mapped for the
     * kernel). Copy one row, hopping page boundaries. */
    void DrawContent() override {
        Process* p=proc_find(pid);
        if(!p || !p->has_win) return;
        int cx=x+2, cy=y+26;
        int cw=w-4, ch=h-28;
        int sw=(int)p->win_w, sh=(int)p->win_h;
        int rows=ch<sh?ch:sh, cols=cw<sw?cw:sw;
        for(int row=0;row<rows;row++){
            int py=cy+row;
            if(py<0||py>=SH) continue;
            int x0=cx<0?-cx:0;
            int x1=cols; if(cx+x1>SW) x1=SW-cx;
            int px=x0;
            while(px<x1){
                uint32_t idx=(uint32_t)row*(uint32_t)sw+(uint32_t)px;
                uint32_t page=idx>>10, off=idx&1023;     /* 1024 pixels per 4 KiB page */
                uint64_t frame=proc_page_frame(p,SURF_FIRST_PAGE+page);
                if(!frame) break;
                int run=(int)(1024-off); if(run>x1-px) run=x1-px;
                const uint32_t* src=(const uint32_t*)(uintptr_t)frame+off;
                uint32_t* dst=&backbuffer[py*SW+cx+px];
                for(int k=0;k<run;k++) dst[k]=src[k]&0xFFFFFF;
                px+=run;
            }
        }
    }

    void OnClickContent(int mx,int my) override {
        proc_push_event(proc_find(pid),EVT_MOUSE_DOWN,mx-(x+2),my-(y+26),1);
    }
};

struct ProcWinHost {
    ProcWindow wins[PROC_MAX];
    Compositor* comp;
    int opened;

    void Init(Compositor* c){
        comp=c; opened=0;
        for(int i=0;i<PROC_MAX;i++) c->Add(&wins[i]);
    }

    ProcWindow* WindowFor(Window* top){
        for(int i=0;i<PROC_MAX;i++) if(top==(Window*)&wins[i]) return &wins[i];
        return 0;
    }

    /* Returns true when something visible changed (caller redraws). */
    bool Sync(){
        bool changed=false;
        for(int i=0;i<PROC_MAX;i++){
            ProcWindow& pw=wins[i];
            Process* p=(pw.pid>0)?proc_find(pw.pid):0;
            if(pw.pid>0){
                if(!p || p->state==PS_ZOMBIE){           /* process ended: window goes away */
                    pw.Close(); pw.pid=-1; changed=true; continue;
                }
                if(!pw.visible){                         /* user clicked the window's X */
                    proc_kill(pw.pid); pw.pid=-1; changed=true; continue;
                }
                if(p->dirty){ p->dirty=false; changed=true; }
            }
        }
        for(int k=0;k<PROC_MAX;k++){                     /* new windows */
            Process* p=&g_procs[k];
            if(p->state==PS_FREE||p->state==PS_ZOMBIE||!p->has_win||!p->win_new) continue;
            int slot=-1;
            for(int i=0;i<PROC_MAX;i++) if(wins[i].pid<=0){ slot=i; break; }
            if(slot<0) continue;
            p->win_new=false;
            ProcWindow& pw=wins[slot];
            pw.pid=p->pid;
            pw.SetTitle(p->win_title);
            pw.w=(int)p->win_w+4; pw.h=(int)p->win_h+28;
            pw.x=70+(opened%8)*34; pw.y=48+(opened%8)*28; opened++;
            if(pw.x+pw.w>SW) pw.x=SW-pw.w; if(pw.x<0) pw.x=0;
            if(pw.y+pw.h>SH-58) pw.y=SH-58-pw.h; if(pw.y<0) pw.y=0;
            pw.restore_x=pw.x; pw.restore_y=pw.y; pw.restore_w=pw.w; pw.restore_h=pw.h;
            pw.Open();
            for(int j=0;j<comp->count;j++) if(comp->Get(j)==(Window*)&pw){ comp->BringToFront(j); break; }
            changed=true;
        }
        return changed;
    }
};

#endif
