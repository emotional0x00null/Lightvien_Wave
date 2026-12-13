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

#ifdef __cplusplus
}
#endif
#endif
