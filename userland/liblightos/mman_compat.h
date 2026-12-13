/* Copyright © 2026 exaspot™ LightOS™. All Rights Reserved. */
#ifndef LIGHTOS_USERLAND_MMAN_COMPAT_H
#define LIGHTOS_USERLAND_MMAN_COMPAT_H

#include "syscall.h"
#include <stdint.h>

/* Namespaced subset for ports; this is not a complete POSIX mmap ABI. */
#define LIGHTOS_MAP_SHARED    0x01
#define LIGHTOS_MAP_PRIVATE   0x02
#define LIGHTOS_MAP_FIXED     0x10
#define LIGHTOS_MAP_ANONYMOUS 0x20
#define LIGHTOS_MAP_FAILED   ((void*)(intptr_t)-1)

static inline void* lightos_posix_mmap(void* hint,unsigned long length,int prot,
                                       int flags,long fd,long offset){
    (void)hint; /* LightOS chooses the address; fixed-address placement is unsupported. */
    if(!length ||
       (prot&~(LIGHTOS_PROT_READ|LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC)) ||
       (prot&(LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC))==
        (LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC) || (flags&LIGHTOS_MAP_FIXED))
        return LIGHTOS_MAP_FAILED;

    if((flags&LIGHTOS_MAP_ANONYMOUS) && (flags&LIGHTOS_MAP_PRIVATE)){
        if(flags!=(LIGHTOS_MAP_PRIVATE|LIGHTOS_MAP_ANONYMOUS))
            return LIGHTOS_MAP_FAILED;
        void* p=lightos_mmap(length);
        if(!p) return LIGHTOS_MAP_FAILED;
        if(lightos_mprotect(p,length,prot)<0){
            (void)lightos_munmap(p,length);
            return LIGHTOS_MAP_FAILED;
        }
        return p;
    }

    /* Shared mappings use a LightOS shared-memory handle in fd. Accept the
     * usual MAP_SHARED|MAP_ANONYMOUS spelling as well as MAP_SHARED alone;
     * the handle is still needed because LightOS has no POSIX shm_open. */
    if((flags==LIGHTOS_MAP_SHARED ||
        flags==(LIGHTOS_MAP_SHARED|LIGHTOS_MAP_ANONYMOUS))){
        if(fd<0 || offset<0 || (offset&4095L)) return LIGHTOS_MAP_FAILED;
        void* p=lightos_shm_map(fd,length,(unsigned long)offset);
        if(!p || lightos_mprotect(p,length,prot)<0){
            if(p) (void)lightos_munmap(p,length);
            return LIGHTOS_MAP_FAILED;
        }
        return p;
    }

    if(flags!=LIGHTOS_MAP_PRIVATE || fd<0 || offset<0 || (offset&4095L) ||
       (prot!=LIGHTOS_PROT_READ && prot!=(LIGHTOS_PROT_READ|LIGHTOS_PROT_EXEC)))
        return LIGHTOS_MAP_FAILED;
    if(prot&LIGHTOS_PROT_EXEC)
    {
        void* p=lightos_mmap_file_exec(fd,length,(unsigned long)offset);
        return p?p:LIGHTOS_MAP_FAILED;
    }
    void* p=lightos_mmap_file(fd,length,(unsigned long)offset);
    return p?p:LIGHTOS_MAP_FAILED;
}

static inline int lightos_posix_munmap(void* address,unsigned long length){
    return lightos_munmap(address,length)<0?-1:0;
}

static inline int lightos_posix_mprotect(void* address,unsigned long length,int prot){
    if((prot&~(LIGHTOS_PROT_READ|LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC)) ||
       (prot&(LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC))==
        (LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC)) return -1;
    return lightos_mprotect(address,length,prot)<0?-1:0;
}

#endif
