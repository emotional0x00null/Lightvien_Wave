/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "stdlib.h"
#include "syscall.h"
#include "thread.h"
#include <stdint.h>

#define HEAP_MARKER 0x4C484541u
#define HEAP_ALIGN 16u
#define MMAP_THRESHOLD (64u*1024u)
#define USER_MMAP_BASE LIGHTOS_USER_MMAP_BASE
#define USER_MMAP_LIMIT LIGHTOS_USER_MMAP_LIMIT

typedef struct __attribute__((aligned(16))) HeapBlock {
    size_t size;
    struct HeapBlock* next;
    uint32_t is_free;
    uint32_t is_mapped;
    uint32_t marker;
    uint32_t reserved;
} HeapBlock;

static HeapBlock* heap_first;
static HeapBlock* heap_last;
static lightos_mutex heap_lock=LIGHTOS_MUTEX_INITIALIZER;

static __attribute__((noreturn)) void lightos_thread_bootstrap(lightos_thread_fn start,void* argument){
    if(start) start(argument);
    (void)lightos_syscall3(LIGHTOS_SYS_THREAD_EXIT,0,0,0);
    for(;;) __asm__ volatile("pause");
}

long lightos_thread_create(lightos_thread_fn start,void* argument){
    if(!start) return -1;
    return lightos_syscall3(LIGHTOS_SYS_THREAD_CREATE,
                            (long)lightos_thread_bootstrap,(long)start,(long)argument);
}

long lightos_thread_join(long tid){
    return lightos_syscall3(LIGHTOS_SYS_THREAD_JOIN,tid,0,0);
}

__attribute__((noreturn)) void lightos_thread_exit(void){
    (void)lightos_syscall3(LIGHTOS_SYS_THREAD_EXIT,0,0,0);
    for(;;) __asm__ volatile("pause");
}

static size_t align_size(size_t n){
    if(n>SIZE_MAX-(HEAP_ALIGN-1u)) return 0;
    return (n+(HEAP_ALIGN-1u))&~(size_t)(HEAP_ALIGN-1u);
}

static HeapBlock* append_brk_block(size_t size){
    uintptr_t old=(uintptr_t)lightos_brk(0);
    if(!old || size>UINTPTR_MAX-sizeof(HeapBlock) ||
       old>UINTPTR_MAX-sizeof(HeapBlock)-size) return 0;
    uintptr_t end=old+sizeof(HeapBlock)+size;
    if((uintptr_t)lightos_brk((void*)end)!=end) return 0;
    HeapBlock* b=(HeapBlock*)old;
    b->size=size; b->next=0; b->is_free=0; b->is_mapped=0;
    b->marker=HEAP_MARKER; b->reserved=0;
    if(heap_last) heap_last->next=b; else heap_first=b;
    heap_last=b;
    return b;
}

static void* malloc_unlocked(size_t requested){
    if(!requested) requested=1;
    size_t size=align_size(requested);
    if(!size || size>SIZE_MAX-sizeof(HeapBlock)) return 0;
    if(size>=MMAP_THRESHOLD){
        void* region=lightos_mmap((unsigned long)(sizeof(HeapBlock)+size));
        if(!region) return 0;
        HeapBlock* b=(HeapBlock*)region;
        b->size=size; b->next=0; b->is_free=0; b->is_mapped=1;
        b->marker=HEAP_MARKER; b->reserved=0;
        return (void*)(b+1);
    }
    for(HeapBlock* b=heap_first;b;b=b->next){
        if(b->marker!=HEAP_MARKER || b->is_mapped) return 0;
        if(b->is_free && b->size>=size){ b->is_free=0; return (void*)(b+1); }
    }
    HeapBlock* b=append_brk_block(size);
    return b?(void*)(b+1):0;
}

void* malloc(size_t requested){
    lightos_mutex_lock(&heap_lock);
    void* result=malloc_unlocked(requested);
    lightos_mutex_unlock(&heap_lock);
    return result;
}

static HeapBlock* checked_block(void* ptr){
    if(!ptr) return 0;
    HeapBlock* b=((HeapBlock*)ptr)-1;
    uintptr_t p=(uintptr_t)b;
    if(b->marker!=HEAP_MARKER || b->is_free ||
       (p&(HEAP_ALIGN-1u)) || !b->size) return 0;
    if(b->is_mapped){
        if(p<USER_MMAP_BASE || p>=USER_MMAP_LIMIT) return 0;
    }else{
        uintptr_t brk=(uintptr_t)lightos_brk(0);
        if(!heap_first || !brk || brk<sizeof(*b) || p<(uintptr_t)heap_first || p>brk-sizeof(*b)) return 0;
    }
    return b;
}

static void free_unlocked(void* ptr){
    HeapBlock* b=checked_block(ptr);
    if(!b) return;
    if(b->is_mapped){
        size_t total=b->size+sizeof(*b);
        (void)lightos_munmap((void*)b,(unsigned long)total);
        return;
    }
    b->is_free=1;
    if(b->next && b->next->marker==HEAP_MARKER && !b->next->is_mapped && b->next->is_free){
        b->size+=sizeof(*b)+b->next->size;
        b->next=b->next->next;
        if(!b->next) heap_last=b;
    }
    HeapBlock* prev=heap_first;
    while(prev && prev->next!=b) prev=prev->next;
    if(prev && prev->is_free){
        prev->size+=sizeof(*prev)+b->size;
        prev->next=b->next;
        if(heap_last==b) heap_last=prev;
    }
}

void free(void* ptr){
    if(!ptr) return;
    lightos_mutex_lock(&heap_lock);
    free_unlocked(ptr);
    lightos_mutex_unlock(&heap_lock);
}

void* calloc(size_t count,size_t size){
    if(size && count>SIZE_MAX/size) return 0;
    size_t bytes=count*size;
    unsigned char* p=(unsigned char*)malloc(bytes);
    if(!p) return 0;
    for(size_t i=0;i<bytes;i++) p[i]=0;
    return p;
}

void* realloc(void* ptr,size_t requested){
    if(!ptr) return malloc(requested);
    if(!requested){ free(ptr); return 0; }
    lightos_mutex_lock(&heap_lock);
    HeapBlock* b=checked_block(ptr);
    if(!b){ lightos_mutex_unlock(&heap_lock); return 0; }
    size_t size=align_size(requested);
    if(!size){ lightos_mutex_unlock(&heap_lock); return 0; }
    if(size<=b->size){ lightos_mutex_unlock(&heap_lock); return ptr; }
    void* moved=malloc_unlocked(requested);
    if(!moved){ lightos_mutex_unlock(&heap_lock); return 0; }
    unsigned char* dst=(unsigned char*)moved;
    const unsigned char* src=(const unsigned char*)ptr;
    for(size_t i=0;i<b->size;i++) dst[i]=src[i];
    free_unlocked(ptr);
    lightos_mutex_unlock(&heap_lock);
    return moved;
}
