/* Copyright © 2026 exaspot™ LightOS™. All Rights Reserved. */
#ifndef LIGHTOS_USERLAND_TIME_COMPAT_H
#define LIGHTOS_USERLAND_TIME_COMPAT_H

#include "syscall.h"
#include <stdint.h>

/* A small source-porting shim, intentionally namespaced to avoid conflicting
 * with a host libc's time.h. It is not a drop-in POSIX implementation. */
typedef struct { int64_t tv_sec; int64_t tv_nsec; } lightos_timespec;
typedef struct { int64_t tv_sec; int64_t tv_usec; } lightos_timeval;

#define LIGHTOS_CLOCK_REALTIME      0
#define LIGHTOS_CLOCK_MONOTONIC     1
#define LIGHTOS_CLOCK_MONOTONIC_RAW 4

static inline int lightos_clock_gettime(int clock_id,lightos_timespec* out){
    if(!out) return -1;
    uint64_t ms;
    if(clock_id==LIGHTOS_CLOCK_REALTIME) ms=lightos_realtime_ms();
    else if(clock_id==LIGHTOS_CLOCK_MONOTONIC || clock_id==LIGHTOS_CLOCK_MONOTONIC_RAW)
        ms=lightos_time_ms();
    else return -1;
    out->tv_sec=(int64_t)(ms/1000ULL);
    out->tv_nsec=(int64_t)(ms%1000ULL)*1000000LL;
    return 0;
}

static inline int lightos_gettimeofday(lightos_timeval* out){
    if(!out) return -1;
    uint64_t ms=lightos_realtime_ms();
    out->tv_sec=(int64_t)(ms/1000ULL);
    out->tv_usec=(int64_t)(ms%1000ULL)*1000LL;
    return 0;
}

/* Sleep rounds up to the kernel's 5 ms scheduler tick. */
static inline int lightos_nanosleep(const lightos_timespec* request,
                                    lightos_timespec* remainder){
    if(!request || request->tv_sec<0 || request->tv_nsec<0 || request->tv_nsec>=1000000000LL)
        return -1;
    if(request->tv_sec>(INT64_MAX-999LL)/1000LL) return -1;
    uint64_t ms=(uint64_t)request->tv_sec*1000ULL+
                ((uint64_t)request->tv_nsec+999999ULL)/1000000ULL;
    lightos_sleep_ms((unsigned long)ms);
    if(remainder){ remainder->tv_sec=0; remainder->tv_nsec=0; }
    return 0;
}

#endif
