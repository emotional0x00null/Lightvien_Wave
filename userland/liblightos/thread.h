/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_USERLAND_THREAD_H
#define LIGHTOS_USERLAND_THREAD_H

#include "syscall.h"
#include <stdint.h>

typedef void (*lightos_thread_fn)(void*);
long lightos_thread_create(lightos_thread_fn start,void* argument);
long lightos_thread_join(long tid);
__attribute__((noreturn)) void lightos_thread_exit(void);

static inline long lightos_futex_wait(volatile uint32_t* address,uint32_t expected){
    return lightos_syscall3(LIGHTOS_SYS_FUTEX_WAIT,(long)address,(long)expected,0);
}
static inline long lightos_futex_wake(volatile uint32_t* address,uint32_t count){
    return lightos_syscall3(LIGHTOS_SYS_FUTEX_WAKE,(long)address,(long)count,0);
}
static inline long lightos_tls_set(void* thread_pointer){
    return lightos_syscall3(LIGHTOS_SYS_TLS_SET,(long)thread_pointer,0,0);
}
static inline void* lightos_tls_get(void){
    return (void*)lightos_syscall3(LIGHTOS_SYS_TLS_GET,0,0,0);
}

/* Private, process-local synchronization. No PI or robust owner recovery. */
typedef struct { unsigned int state; } lightos_mutex;
#define LIGHTOS_MUTEX_INITIALIZER {0u}
static inline void lightos_mutex_init(lightos_mutex* m){ __atomic_store_n(&m->state,0u,__ATOMIC_RELAXED); }
static inline void lightos_mutex_lock(lightos_mutex* m){
    for(;;){
        unsigned int unlocked=0;
        if(__atomic_compare_exchange_n(&m->state,&unlocked,1u,0,
                                       __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) return;
        (void)lightos_futex_wait(&m->state,1u);
    }
}
static inline void lightos_mutex_unlock(lightos_mutex* m){
    unsigned int old=__atomic_exchange_n(&m->state,0u,__ATOMIC_RELEASE);
    if(old) (void)lightos_futex_wake(&m->state,1u);
}

typedef struct { uint32_t sequence; } lightos_cond;
#define LIGHTOS_COND_INITIALIZER {0u}
static inline void lightos_cond_init(lightos_cond* c){ __atomic_store_n(&c->sequence,0u,__ATOMIC_RELAXED); }
static inline void lightos_cond_wait(lightos_cond* c,lightos_mutex* m){
    uint32_t observed=__atomic_load_n(&c->sequence,__ATOMIC_ACQUIRE);
    lightos_mutex_unlock(m);
    (void)lightos_futex_wait(&c->sequence,observed);
    lightos_mutex_lock(m);
}
static inline void lightos_cond_signal(lightos_cond* c){
    __atomic_add_fetch(&c->sequence,1u,__ATOMIC_RELEASE);
    (void)lightos_futex_wake(&c->sequence,1u);
}
static inline void lightos_cond_broadcast(lightos_cond* c){
    __atomic_add_fetch(&c->sequence,1u,__ATOMIC_RELEASE);
    (void)lightos_futex_wake(&c->sequence,0xFFFFFFFFu);
}

#endif
