/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef PRESENT_H
#define PRESENT_H
/*
 * present.h — backbuffer (SW x SH) -> real framebuffer (screen_w x screen_h)
 * ===========================================================================
 * The GUI is always drawn at 1024x768. On real hardware GRUB/UEFI often hands
 * the kernel a different mode (1920x1080, 1366x768, 1280x1024 ...). Instead of
 * leaving the picture in a corner, the frame is stretched to fill the screen
 * with bilinear filtering (integer maths only):
 *   - exact 1024x768 -> plain fast row copy,
 *   - everything else -> vertical lerp of the two source rows into a line
 *     buffer, then a horizontal lerp per destination pixel.
 */
#include <stdint.h>
#include "shared.h"
extern uint32_t* backbuffer;
extern uint32_t* vram;
extern uint32_t  screen_pitch, screen_w, screen_h;

static inline uint32_t pr_lerp(uint32_t a,uint32_t b,uint32_t t){      /* t: 0..256 */
    uint32_t rb=(((a&0x00FF00FFu)*(256u-t)+(b&0x00FF00FFu)*t)>>8)&0x00FF00FFu;
    uint32_t g =(((a&0x0000FF00u)*(256u-t)+(b&0x0000FF00u)*t)>>8)&0x0000FF00u;
    return rb|g;
}

static inline void PresentBackbuffer(){
    const uint32_t dw=screen_w, dh=screen_h;
    if(!vram||dw==0||dh==0) return;
    if(dw==(uint32_t)SW&&dh==(uint32_t)SH){
        for(uint32_t y=0;y<dh;y++){
            const uint32_t* s=backbuffer+(uint32_t)y*SW;
            uint32_t* d=(uint32_t*)((uint8_t*)vram+(uint32_t)y*screen_pitch);
            uint32_t chunks=(SW*4)/16;
            __asm__ volatile(
                "1:movdqu (%0),%%xmm0\nmovdqu %%xmm0,(%1)\n"
                "add $16,%0\nadd $16,%1\ndec %2\njnz 1b\n"
                :"+r"(s),"+r"(d),"+r"(chunks)::"xmm0","memory");
        }
        return;
    }
    static uint16_t xi[4096]; static uint16_t xf[4096]; static uint32_t tab_dw=0;
    static uint32_t line[SW];
    const uint32_t cdw=dw>4096?4096:dw;
    if(tab_dw!=cdw){
        for(uint32_t x=0;x<cdw;x++){
            uint32_t pos=cdw>1?(uint32_t)(((uint64_t)x*(SW-1)*256)/(cdw-1)):0;
            xi[x]=(uint16_t)(pos>>8); xf[x]=(uint16_t)(pos&255);
        }
        tab_dw=cdw;
    }
    for(uint32_t y=0;y<dh;y++){
        uint32_t ypos=dh>1?(uint32_t)(((uint64_t)y*(SH-1)*256)/(dh-1)):0;
        uint32_t y0=ypos>>8, fy=ypos&255, y1=(y0+1<(uint32_t)SH)?y0+1:y0;
        const uint32_t* r0=backbuffer+y0*SW;
        const uint32_t* r1=backbuffer+y1*SW;
        if(fy==0){ for(uint32_t i=0;i<(uint32_t)SW;i++) line[i]=r0[i]; }
        else      { for(uint32_t i=0;i<(uint32_t)SW;i++) line[i]=pr_lerp(r0[i],r1[i],fy); }
        uint32_t* d=(uint32_t*)((uint8_t*)vram+y*screen_pitch);
        for(uint32_t x=0;x<cdw;x++){
            uint32_t x0=xi[x], x1=(x0+1<(uint32_t)SW)?x0+1:x0;
            d[x]=pr_lerp(line[x0],line[x1],xf[x]);
        }
    }
}
#endif
