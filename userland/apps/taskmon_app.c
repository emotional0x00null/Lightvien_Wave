/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
/* Task Monitor — asks the kernel for the live process table (SYS_PROC_LIST)
 * and shows every program that is running right now. It sleeps in the kernel
 * between refreshes (blocking syscall with timeout), so it costs no CPU. */
#include "../liblightos/gfx.h"

static lo_surface S;
static const char* state_name(unsigned int s){
    switch(s){ case 1: return "ready"; case 2: return "running"; case 3: return "waiting"; case 4: return "exiting"; }
    return "?";
}

void _start(void){
    S=lo_window(420,230,"Task Monitor");
    if(!S.px) lightos_exit(1);
    lightos_procinfo list[8];
    unsigned int last_cpu[8]={0}; unsigned int last_pid[8]={0};
    unsigned long last_t=lightos_time_ms();
    for(;;){
        long n=lightos_proc_list(list,8);
        unsigned long now=lightos_time_ms(); unsigned long dt=now-last_t; if(!dt) dt=1;
        lo_rect(&S,0,0,S.w,S.h,0x161B21);
        lo_rect(&S,0,0,S.w,22,0x27303A);
        lo_text(&S,10,7,"PID",0xA0ACB8); lo_text(&S,54,7,"NAME",0xA0ACB8);
        lo_text(&S,190,7,"STATE",0xA0ACB8); lo_text(&S,262,7,"CPU%",0xA0ACB8); lo_text(&S,320,7,"MEM KB",0xA0ACB8);
        char b[24];
        unsigned int new_cpu[8], new_pid[8];
        for(long i=0;i<n;i++){
            int y=30+(int)i*22;
            unsigned int pct=0;
            for(int k=0;k<8;k++) if(last_pid[k]==list[i].pid && list[i].pid){
                unsigned int d=list[i].cpu_ms-last_cpu[k]; pct=(unsigned int)((d*100UL)/dt); if(pct>100) pct=100;
            }
            new_cpu[i]=list[i].cpu_ms; new_pid[i]=list[i].pid;
            unsigned int col=pct>50?0xFF7B6B:(pct>10?0xF5C26B:0xDDE6EE);
            lo_itoa(list[i].pid,b);      lo_text(&S,10,y,b,0xDDE6EE);
            lo_text(&S,54,y,list[i].name,0xFFFFFF);
            lo_text(&S,190,y,state_name(list[i].state),0x8FD3A8);
            lo_itoa(pct,b);              lo_text(&S,262,y,b,col);
            lo_itoa(list[i].mem_kb,b);   lo_text(&S,320,y,b,0xDDE6EE);
        }
        for(int k=0;k<8;k++){ last_pid[k]=(k<n)?new_pid[k]:0; last_cpu[k]=(k<n)?new_cpu[k]:0; }
        last_t=now;
        lo_text(&S,10,S.h-14,"live process table from the kernel",0x5C6670);
        lightos_win_present();
        lightos_event ev;
        (void)lightos_event_wait(&ev,500);        /* sleep until input or 500 ms */
    }
}
