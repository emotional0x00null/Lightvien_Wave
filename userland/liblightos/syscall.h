/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_USERLAND_SYSCALL_H
#define LIGHTOS_USERLAND_SYSCALL_H

/* Stable, deliberately small user/kernel ABI shared by Ring 3 code and the
 * kernel dispatcher. This is a LightOS API, not a Linux/POSIX ABI. */
#define LIGHTOS_SYS_WRITE_CHAR 1
#define LIGHTOS_SYS_EXIT       2
#define LIGHTOS_SYS_CONSOLE_WRITE 3
#define LIGHTOS_SYS_OPEN       4
#define LIGHTOS_SYS_READ       5
#define LIGHTOS_SYS_CLOSE      6
#define LIGHTOS_SYS_FILE_WRITE 7
#define LIGHTOS_SYS_SEEK       8

#define LIGHTOS_OPEN_READ   0x01
#define LIGHTOS_OPEN_WRITE  0x02
#define LIGHTOS_OPEN_CREATE 0x04
#define LIGHTOS_OPEN_TRUNC  0x08
#define LIGHTOS_OPEN_APPEND 0x10


/* ── Process / desktop ABI (see kernel/proc.h) ───────────────────────── */
#define LIGHTOS_SYS_YIELD       9
#define LIGHTOS_SYS_SLEEP_MS    10
#define LIGHTOS_SYS_GETPID      11
#define LIGHTOS_SYS_WIN_CREATE  12
#define LIGHTOS_SYS_WIN_PRESENT 13
#define LIGHTOS_SYS_EVENT_WAIT  14
#define LIGHTOS_SYS_SPAWN       15
#define LIGHTOS_SYS_TIME_MS     16
#define LIGHTOS_SYS_WIN_TITLE   17
#define LIGHTOS_SYS_PROC_LIST   18
#define LIGHTOS_SYS_BRK         19
#define LIGHTOS_SYS_MMAP        20
#define LIGHTOS_SYS_MUNMAP      21
#define LIGHTOS_SYS_THREAD_CREATE 22
#define LIGHTOS_SYS_THREAD_EXIT   23
#define LIGHTOS_SYS_THREAD_JOIN   24
#define LIGHTOS_SYS_GETTID        25
#define LIGHTOS_SYS_FUTEX_WAIT    26
#define LIGHTOS_SYS_FUTEX_WAKE    27
#define LIGHTOS_SYS_TLS_SET       28
#define LIGHTOS_SYS_TLS_GET       29
#define LIGHTOS_SYS_MMAP_FILE      30
#define LIGHTOS_SYS_MMAP_FILE_EXEC 31
#define LIGHTOS_SYS_FSTAT          32
#define LIGHTOS_SYS_STAT           33
#define LIGHTOS_SYS_LISTDIR        34
#define LIGHTOS_SYS_MPROTECT       35
#define LIGHTOS_SYS_REALTIME_MS    36
#define LIGHTOS_SYS_SHM_CREATE     37
#define LIGHTOS_SYS_SHM_CLOSE      38
#define LIGHTOS_SYS_SHM_MAP        39
#define LIGHTOS_SYS_MKDIR          40
#define LIGHTOS_SYS_UNLINK         41
#define LIGHTOS_SYS_RMDIR          42
#define LIGHTOS_SYS_RENAME         43

#define LIGHTOS_PROT_NONE  0
#define LIGHTOS_PROT_READ  1
#define LIGHTOS_PROT_WRITE 2
#define LIGHTOS_PROT_EXEC  4

/* Current user virtual layout constants shared with the bootstrap allocator. */
#define LIGHTOS_USER_VA_BASE    0x0000008000000000ULL
#define LIGHTOS_USER_MMAP_BASE  (LIGHTOS_USER_VA_BASE+0x02000000ULL)
#define LIGHTOS_USER_MMAP_LIMIT (LIGHTOS_USER_VA_BASE+0x1FFEF000ULL)

#define LIGHTOS_EVT_NONE       0
#define LIGHTOS_EVT_KEY        1   /* a = unicode code point */
#define LIGHTOS_EVT_MOUSE_DOWN 2   /* a,b = x,y inside the window surface */
#define LIGHTOS_EVT_MOUSE_UP   3
#define LIGHTOS_EVT_MOUSE_MOVE 4

typedef struct { unsigned int type; int a, b, c; } lightos_event;
typedef struct { unsigned int pid, state, cpu_ms, mem_kb; char name[32]; } lightos_procinfo;
typedef struct { unsigned long long size; unsigned int mode, inode; } lightos_stat;
typedef struct { unsigned int inode, mode; char name[32]; } lightos_dirent;

#ifdef __cplusplus
extern "C" {
#endif

static inline long lightos_syscall3(long number, long arg1, long arg2, long arg3){
    register long result __asm__("rax")=number;
    __asm__ volatile("int $0x80"
                     : "+a"(result)
                     : "D"(arg1), "S"(arg2), "d"(arg3)
                     : "rcx", "r11", "memory");
    return result;
}

/* File paths are absolute VFS paths; create/write support is bounded by CFS. */
static inline long lightos_open(const char* path,int flags){
    return lightos_syscall3(LIGHTOS_SYS_OPEN,(long)path,flags,0);
}
static inline long lightos_read(long fd,void* buffer,unsigned long capacity){
    return lightos_syscall3(LIGHTOS_SYS_READ,fd,(long)buffer,(long)capacity);
}
static inline long lightos_close(long fd){
    return lightos_syscall3(LIGHTOS_SYS_CLOSE,fd,0,0);
}
static inline long lightos_fstat(long fd,lightos_stat* out){
    return lightos_syscall3(LIGHTOS_SYS_FSTAT,fd,(long)out,0);
}
static inline long lightos_stat_path(const char* path,lightos_stat* out){
    return lightos_syscall3(LIGHTOS_SYS_STAT,(long)path,(long)out,0);
}
static inline long lightos_listdir(const char* path,lightos_dirent* out,unsigned long capacity){
    return lightos_syscall3(LIGHTOS_SYS_LISTDIR,(long)path,(long)out,(long)capacity);
}
static inline long lightos_write(long fd,const void* buffer,unsigned long length){
    const unsigned char* bytes=(const unsigned char*)buffer;
    unsigned long total=0;
    while(total<length){
        unsigned long part=length-total;
        if(part>4096) part=4096;
        long written=lightos_syscall3(LIGHTOS_SYS_FILE_WRITE,
                                      fd,(long)(bytes+total),(long)part);
        if(written<0) return written;
        if(written==0 || (unsigned long)written>part) return (long)total;
        total+=(unsigned long)written;
    }
    return (long)total;
}
static inline long lightos_seek(long fd,long offset,int whence){
    return lightos_syscall3(LIGHTOS_SYS_SEEK,fd,offset,whence);
}
/* CandleFS path mutation calls. rmdir only removes empty directories. */
static inline long lightos_mkdir(const char* path){
    return lightos_syscall3(LIGHTOS_SYS_MKDIR,(long)path,0,0);
}
static inline long lightos_unlink(const char* path){
    return lightos_syscall3(LIGHTOS_SYS_UNLINK,(long)path,0,0);
}
static inline long lightos_rmdir(const char* path){
    return lightos_syscall3(LIGHTOS_SYS_RMDIR,(long)path,0,0);
}
static inline long lightos_rename(const char* old_path,const char* new_path){
    return lightos_syscall3(LIGHTOS_SYS_RENAME,(long)old_path,(long)new_path,0);
}
static inline long lightos_console_write(const void* buffer,unsigned long length){
    const unsigned char* bytes=(const unsigned char*)buffer;
    unsigned long total=0;
    while(total<length){
        unsigned long part=length-total;
        if(part>4096) part=4096;
        long written=lightos_syscall3(LIGHTOS_SYS_CONSOLE_WRITE,
                                      (long)(bytes+total),(long)part,0);
        if(written<0) return written;
        if(written==0 || (unsigned long)written>part) return (long)total;
        total+=(unsigned long)written;
    }
    return (long)total;
}
static inline __attribute__((noreturn)) void lightos_exit(int status){
    (void)status; /* Exit status is not represented by the current kernel ABI. */
    (void)lightos_syscall3(LIGHTOS_SYS_EXIT,0,0,0);
    for(;;) __asm__ volatile("pause");
}

static inline void lightos_yield(void){ (void)lightos_syscall3(LIGHTOS_SYS_YIELD,0,0,0); }
static inline void lightos_sleep_ms(unsigned long ms){ (void)lightos_syscall3(LIGHTOS_SYS_SLEEP_MS,(long)ms,0,0); }
static inline long lightos_getpid(void){ return lightos_syscall3(LIGHTOS_SYS_GETPID,0,0,0); }
static inline unsigned long lightos_time_ms(void){ return (unsigned long)lightos_syscall3(LIGHTOS_SYS_TIME_MS,0,0,0); }
/* Wall clock in Unix milliseconds, sourced from the platform RTC. */
static inline unsigned long long lightos_realtime_ms(void){
    return (unsigned long long)lightos_syscall3(LIGHTOS_SYS_REALTIME_MS,0,0,0);
}
/* Returns the address of a w*h array of 0x00RRGGBB pixels, or 0 on failure. */
static inline unsigned int* lightos_win_create(int w,int h,const char* title){
    return (unsigned int*)lightos_syscall3(LIGHTOS_SYS_WIN_CREATE,w,h,(long)title);
}
static inline void lightos_win_present(void){ (void)lightos_syscall3(LIGHTOS_SYS_WIN_PRESENT,0,0,0); }
static inline void lightos_win_title(const char* t){ (void)lightos_syscall3(LIGHTOS_SYS_WIN_TITLE,(long)t,0,0); }
/* timeout_ms: 0 = poll, -1 = block until an event arrives. Returns 1 if *ev filled. */
static inline long lightos_event_wait(lightos_event* ev,long timeout_ms){
    return lightos_syscall3(LIGHTOS_SYS_EVENT_WAIT,(long)ev,timeout_ms,0);
}
static inline long lightos_spawn(const char* path){ return lightos_syscall3(LIGHTOS_SYS_SPAWN,(long)path,0,0); }
/* argv/envp are NULL-terminated vectors of at most eight short strings each. */
static inline long lightos_spawnve(const char* path,const char* const argv[],
                                   const char* const envp[]){
    return lightos_syscall3(LIGHTOS_SYS_SPAWN,(long)path,(long)argv,(long)envp);
}
static inline long lightos_spawnv(const char* path,const char* const argv[]){
    return lightos_spawnve(path,argv,0);
}
static inline long lightos_proc_list(lightos_procinfo* out,long cap){
    return lightos_syscall3(LIGHTOS_SYS_PROC_LIST,(long)out,cap,0);
}
/* Query or change this process's contiguous heap end. Returns the current
 * break unchanged if the request is outside the process heap window or RAM is
 * exhausted. This is a small freestanding primitive, not POSIX mmap. */
static inline void* lightos_brk(void* requested_end){
    return (void*)lightos_syscall3(LIGHTOS_SYS_BRK,(long)requested_end,0,0);
}
/* Anonymous private RW/NX memory. Length is rounded to pages by the kernel;
 * returns 0 on failure. munmap requires a page-aligned base and returns 0 or -1. */
static inline void* lightos_mmap(unsigned long length){
    return (void*)lightos_syscall3(LIGHTOS_SYS_MMAP,(long)length,0,0);
}
static inline long lightos_munmap(void* address,unsigned long length){
    return lightos_syscall3(LIGHTOS_SYS_MUNMAP,(long)address,(long)length,0);
}
static inline long lightos_mprotect(void* address,unsigned long length,int protection){
    return lightos_syscall3(LIGHTOS_SYS_MPROTECT,(long)address,(long)length,protection);
}
/* Read-only private mapping of an open file descriptor. Pages are loaded on
 * first access; file offset must be page-aligned and the view must fit in CFS. */
static inline void* lightos_mmap_file(long fd,unsigned long length,unsigned long offset){
    return (void*)lightos_syscall3(LIGHTOS_SYS_MMAP_FILE,fd,(long)length,(long)offset);
}
/* Read-only executable file view for a user-mode ELF loader. */
static inline void* lightos_mmap_file_exec(long fd,unsigned long length,unsigned long offset){
    return (void*)lightos_syscall3(LIGHTOS_SYS_MMAP_FILE_EXEC,fd,(long)length,(long)offset);
}
static inline long lightos_gettid(void){ return lightos_syscall3(LIGHTOS_SYS_GETTID,0,0,0); }
/* Shared objects are inherited by child processes created with lightos_spawn. */
static inline long lightos_shm_create(unsigned long length){
    return lightos_syscall3(LIGHTOS_SYS_SHM_CREATE,(long)length,0,0);
}
static inline long lightos_shm_close(long handle){
    return lightos_syscall3(LIGHTOS_SYS_SHM_CLOSE,handle,0,0);
}
static inline void* lightos_shm_map(long handle,unsigned long length,unsigned long offset){
    return (void*)lightos_syscall3(LIGHTOS_SYS_SHM_MAP,handle,(long)length,(long)offset);
}

#ifdef __cplusplus
}
#endif
#endif
