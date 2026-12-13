/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_USERLAND_STDLIB_H
#define LIGHTOS_USERLAND_STDLIB_H

/* Bootstrap freestanding allocation API. Uses a futex mutex; not POSIX libc. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
void* malloc(size_t size);
void  free(void* ptr);
void* calloc(size_t count,size_t size);
void* realloc(void* ptr,size_t size);
#ifdef __cplusplus
}
#endif

#endif
