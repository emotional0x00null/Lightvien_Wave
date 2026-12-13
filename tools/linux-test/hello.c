#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
int main(int argc,char**argv){
    printf("Hello from a Linux (musl) program on Lightvien! argc=%d\n",argc);
    char* p=malloc(1<<20); memset(p,0x5a,1<<20); printf("malloc 1MB ok: %d\n",p[12345]);
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); printf("monotonic: %ld s\n",(long)ts.tv_sec);
    struct timespec sl={0,200000000}; nanosleep(&sl,0); puts("slept 200ms");
    FILE* f=fopen("/Apps","r"); printf("fopen /Apps -> %s\n",f?"opened":"failed (expected for a directory)");
    double x=3.0; for(int i=0;i<10;i++) x=x*1.5+1; printf("float math: %.2f\n",x);
    fflush(stdout); return 0;
}
