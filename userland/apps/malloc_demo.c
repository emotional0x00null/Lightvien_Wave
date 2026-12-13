/* Freestanding allocator smoke example; run by opening /Apps/MallocDemo.elf. */
#include "../liblightos/stdlib.h"
#include "../liblightos/syscall.h"

void _start(void){
    static const char ok[]="MallocDemo: malloc/calloc/realloc/free OK.\n";
    static const char fail[]="MallocDemo: allocation check failed.\n";
    unsigned char* a=(unsigned char*)malloc(64);
    unsigned char* z=(unsigned char*)calloc(32,2);
    if(!a || !z){ (void)lightos_console_write(fail,sizeof(fail)-1); lightos_exit(1); }
    a[0]=0x4c; a[63]=0x53;
    for(int i=0;i<64;i++) if(z[i]!=0){
        (void)lightos_console_write(fail,sizeof(fail)-1); lightos_exit(2);
    }
    unsigned char* grown=(unsigned char*)realloc(a,8192);
    if(!grown || grown[0]!=0x4c || grown[63]!=0x53){
        (void)lightos_console_write(fail,sizeof(fail)-1); lightos_exit(3);
    }
    unsigned char* mapped=(unsigned char*)malloc(96u*1024u);
    if(!mapped){
        (void)lightos_console_write(fail,sizeof(fail)-1); lightos_exit(4);
    }
    mapped[0]=0x4d; mapped[96u*1024u-1]=0x50;
    if(mapped[0]!=0x4d || mapped[96u*1024u-1]!=0x50){
        (void)lightos_console_write(fail,sizeof(fail)-1); lightos_exit(5);
    }
    free(mapped);
    unsigned char* mapped_again=(unsigned char*)malloc(96u*1024u);
    if(!mapped_again || mapped_again[0]!=0 || mapped_again[96u*1024u-1]!=0){
        (void)lightos_console_write(fail,sizeof(fail)-1); lightos_exit(6);
    }
    free(mapped_again); free(grown); free(z);
    (void)lightos_console_write(ok,sizeof(ok)-1);
    lightos_exit(0);
}
