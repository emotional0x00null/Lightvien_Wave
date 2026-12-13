#include "../liblightos/syscall.h"

/* Small standalone app demonstrating per-process demand-allocated heap pages. */
void _start(void){
    static const char ok[]="HeapDemo: allocated, touched, and released 8 KiB.\n";
    static const char fail[]="HeapDemo: heap request failed.\n";
    unsigned char* base=(unsigned char*)lightos_brk(0);
    if(!base || lightos_brk(base+8192)!=(void*)(base+8192)){
        (void)lightos_console_write(fail,sizeof(fail)-1);
        lightos_exit(1);
    }
    base[0]=0x4c;
    base[4096]=0x4f;
    if(base[0]!=0x4c || base[4096]!=0x4f || lightos_brk(base)!=base){
        (void)lightos_console_write(fail,sizeof(fail)-1);
        lightos_exit(2);
    }
    (void)lightos_console_write(ok,sizeof(ok)-1);
    lightos_exit(0);
}
