/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
/* minimp3 implementation for the freestanding Lightvien kernel image.
 * Upstream minimp3 is public domain (CC0 dedication; see minimp3.h). */
#include <stddef.h>
#include <stdint.h>

#define MINIMP3_NO_SIMD
#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

/* This freestanding target has no libc. Keep the decoder's memory helpers
   local to this kernel-linked object, with the standard C ABI. */
extern "C" void* memcpy(void* dst,const void* src,size_t n) noexcept {
    uint8_t* d=(uint8_t*)dst;const uint8_t* s=(const uint8_t*)src;
    for(size_t i=0;i<n;i++)d[i]=s[i];return dst;
}
extern "C" void* memset(void* dst,int value,size_t n) noexcept {
    uint8_t* d=(uint8_t*)dst;for(size_t i=0;i<n;i++)d[i]=(uint8_t)value;return dst;
}
extern "C" void* memmove(void* dst,const void* src,size_t n) noexcept {
    uint8_t* d=(uint8_t*)dst;const uint8_t* s=(const uint8_t*)src;
    if(d<s){for(size_t i=0;i<n;i++)d[i]=s[i];}
    else if(d>s){while(n){n--;d[n]=s[n];}}
    return dst;
}
