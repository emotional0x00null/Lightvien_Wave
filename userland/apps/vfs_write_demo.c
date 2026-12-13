/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "../liblightos/syscall.h"

/* Sample for the new user API. Loaded as a Multiboot module and run by
 * kernel/ring3.h's run_all_user_modules() in its own isolated address space,
 * after hello.elf. Closing the handle asks the kernel to flush CandleFS. */
void _start(void){
    static const char path[]="/Users/Default/browser-profile.demo";
    static const char payload[]="LightOS user ELF file write works.\n";
    long fd=lightos_open(path,LIGHTOS_OPEN_WRITE|LIGHTOS_OPEN_CREATE|
                              LIGHTOS_OPEN_TRUNC);
    if(fd<0) lightos_exit(1);
    if(lightos_write(fd,payload,sizeof(payload)-1)!=(long)(sizeof(payload)-1)){
        (void)lightos_close(fd);
        lightos_exit(2);
    }
    if(lightos_seek(fd,0,0)<0){
        (void)lightos_close(fd);
        lightos_exit(3);
    }
    (void)lightos_close(fd);
    lightos_exit(0);
}
