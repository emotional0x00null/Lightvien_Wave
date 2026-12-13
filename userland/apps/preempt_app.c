/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
/* Preempt — a deliberately selfish program. It NEVER yields and never blocks:
 * it burns CPU in a busy loop between frames. On a cooperative system that
 * would freeze everything; here the PIT timer preempts it, so the desktop and
 * every other process keep running. Watch its "spins" counter while using the
 * Calculator. */
#include "../liblightos/gfx.h"

static const short SIN60[60]={0,105,208,309,407,500,588,669,743,809,866,914,951,978,995,1000,995,978,951,914,866,809,743,669,588,500,407,309,208,105,0,-105,-208,-309,-407,-500,-588,-669,-743,-809,-866,-914,-951,-978,-995,-1000,-995,-978,-951,-914,-866,-809,-743,-669,-588,-500,-407,-309,-208,-105};
static lo_surface S;

static void hand(int cx,int cy,int len,int k,unsigned int col){
    int sx=SIN60[k%60], cxn=SIN60[(k+15)%60];   /* cos = sin(+90deg) */
    lo_line(&S,cx,cy,cx+sx*len/1000,cy-cxn*len/1000,col);
}

void _start(void){
    S=lo_window(280,200,"Preempt demo (never yields)");
    if(!S.px) lightos_exit(1);
    unsigned long spins=0, frames=0, start=lightos_time_ms(), next=start;
    char num[24];
    for(;;){
        unsigned long now=lightos_time_ms();
        spins++;                                  /* pure CPU burn: no syscall in this path */
        if(now<next) continue;                    /* busy-wait until next frame */
        next=now+33; frames++;
        lo_rect(&S,0,0,S.w,S.h,0x10161C);
        for(int k=0;k<60;k++){
            int sx=SIN60[k], cs=SIN60[(k+15)%60];
            lo_pixel(&S,90+sx*70/1000,100-cs*70/1000,k%5?0x4A5560:0xC0C8D0);
        }
        int sec=(int)((now-start)/1000);
        hand(90,100,62,(int)(frames*2)%60,0x58D68D);
        hand(90,100,40,(sec%60),0xF5B041);
        lo_rect(&S,88,98,5,5,0xFFFFFF);
        lo_text(&S,176,22,"pid",0x7F8C98);   lo_itoa(lightos_getpid(),num);        lo_text(&S,176,34,num,0xFFFFFF);
        lo_text(&S,176,58,"uptime s",0x7F8C98); lo_itoa(sec,num);                   lo_text(&S,176,70,num,0xFFFFFF);
        lo_text(&S,176,94,"spins",0x7F8C98); lo_itoa((long)(spins/1000),num);       lo_text(&S,176,106,num,0xFFFFFF);
        lo_text(&S,176,118,"(thousands)",0x5C6670);
        lo_text(&S,10,S.h-26,"100% CPU, yet desktop stays",0xE74C3C);
        lo_text(&S,10,S.h-14,"responsive: preemptive timer",0xE74C3C);
        lightos_win_present();
        lightos_event ev;
        while(lightos_event_wait(&ev,0)) {}       /* drain input, never block */
    }
}
