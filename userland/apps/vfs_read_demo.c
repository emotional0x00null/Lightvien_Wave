/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "../liblightos/syscall.h"

/* Sample for the new user API. Loaded as a Multiboot module and run by
 * kernel/ring3.h's run_all_user_modules() in its own isolated address space,
 * after hello.elf. */
void _start(void){
    static const char path[]="/Users/Default/Documents/readme.txt";
    static const char missing[]="Could not open VFS file.\n";
    static const char heading[]="Read from LightOS VFS:\n";
    char buffer[512];
    long fd=lightos_open(path,LIGHTOS_OPEN_READ);
    if(fd<0){
        (void)lightos_console_write(missing,sizeof(missing)-1);
        lightos_exit(1);
    }
    (void)lightos_console_write(heading,sizeof(heading)-1);
    for(;;){
        long count=lightos_read(fd,buffer,sizeof(buffer));
        if(count<=0) break;
        (void)lightos_console_write(buffer,(unsigned long)count);
    }
    (void)lightos_close(fd);
    lightos_exit(0);
}
