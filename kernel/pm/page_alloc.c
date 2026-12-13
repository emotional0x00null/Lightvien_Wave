/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "page_alloc.h"

#define PAGE_SHIFT 12u
#define PAGE_SIZE  (1u<<PAGE_SHIFT)
#define FRAME_LIMIT (1u<<20) /* manage physical memory below 4 GiB */
#define BITMAP_WORDS (FRAME_LIMIT/32u)

static uint32_t frame_bitmap[BITMAP_WORDS] __attribute__((aligned(4096)));
static uint32_t free_frames;
static uint32_t total_frames; /* snapshot of free_frames right after init,
                                  before any page_allocator_reserve() calls —
                                  this is the real "usable RAM" denominator
                                  for a used/free percentage (bkz.
                                  page_allocator_total_count()) */
static uint32_t scan_hint=256; /* keep the first MiB unavailable */
static int initialized;
static uint64_t detected_kb; /* every usable region of the firmware memory map, also above 4 GiB */

typedef struct __attribute__((packed)) {
    uint32_t size;
    uint64_t base;
    uint64_t length;
    uint32_t type;
} multiboot_mmap_entry_t;

static int frame_used(uint32_t frame){
    return (frame_bitmap[frame>>5]>>(frame&31u))&1u;
}
static void set_frame(uint32_t frame,int used){
    uint32_t mask=1u<<(frame&31u),*word=&frame_bitmap[frame>>5];
    int was=((*word&mask)!=0);
    if(used && !was){*word|=mask;if(free_frames)free_frames--;}
    else if(!used && was){*word&=~mask;free_frames++;}
}

void page_allocator_reserve(uint64_t address,uint64_t length){
    if(!initialized||!length||address>=0x100000000ULL)return;
    uint64_t end=address+length;
    if(end<address||end>0x100000000ULL)end=0x100000000ULL;
    uint64_t first=address>>PAGE_SHIFT;
    uint64_t last=(end+PAGE_SIZE-1)>>PAGE_SHIFT;
    if(last>FRAME_LIMIT)last=FRAME_LIMIT;
    for(uint64_t f=first;f<last;f++)set_frame((uint32_t)f,1);
}

static void release_usable_range(uint64_t base,uint64_t length){
    if(!length||base>=0x100000000ULL)return;
    uint64_t end=base+length;
    if(end<base||end>0x100000000ULL)end=0x100000000ULL;
    uint64_t first=(base+PAGE_SIZE-1)>>PAGE_SHIFT;
    uint64_t last=end>>PAGE_SHIFT;
    if(first<256)first=256;
    if(last>FRAME_LIMIT)last=FRAME_LIMIT;
    for(uint64_t f=first;f<last;f++)set_frame((uint32_t)f,0);
}

void page_allocator_init(uint32_t mmap_addr,uint32_t mmap_length,
                         uint32_t mem_upper_kb){
    for(uint32_t i=0;i<BITMAP_WORDS;i++)frame_bitmap[i]=0xFFFFFFFFu;
    free_frames=0;scan_hint=256;initialized=1;detected_kb=0;
    if(mmap_addr&&mmap_length){
        const uint8_t* map=(const uint8_t*)(uintptr_t)mmap_addr;
        uint32_t offset=0;
        while(offset<=mmap_length && mmap_length-offset>=sizeof(uint32_t)){
            uint32_t size=*(const uint32_t*)(const void*)(map+offset);
            if(size<20||size>mmap_length-offset-sizeof(uint32_t))break;
            const multiboot_mmap_entry_t* e=
                (const multiboot_mmap_entry_t*)(const void*)(map+offset);
            if(e->type==1){ release_usable_range(e->base,e->length); detected_kb+=e->length/1024u; }
            offset+=size+(uint32_t)sizeof(uint32_t);
        }
    }else if(mem_upper_kb){
        /* Multiboot's legacy mem_upper describes contiguous RAM above 1 MiB. */
        release_usable_range(0x100000ULL,(uint64_t)mem_upper_kb*1024ULL);
        detected_kb=(uint64_t)mem_upper_kb+1024u;   /* legacy field only: no memory map available */
    }
    total_frames=free_frames; /* kernel_main henüz hiçbir page_allocator_reserve()
                                  çağırmadı — bu yüzden şu an free_frames ==
                                  "sistemde var olan toplam kullanılabilir RAM" */
}

uint64_t page_alloc_frame(void){
    if(!initialized||!free_frames)return 0;
    for(uint32_t scanned=0;scanned<FRAME_LIMIT-256;scanned++){
        uint32_t f=scan_hint+scanned;
        if(f>=FRAME_LIMIT)f=256+(f-FRAME_LIMIT);
        if(!frame_used(f)){
            set_frame(f,1);
            scan_hint=f+1;
            if(scan_hint>=FRAME_LIMIT)scan_hint=256;
            return (uint64_t)f*PAGE_SIZE;
        }
    }
    return 0;
}

uint64_t page_alloc_contig(uint32_t frames,uint64_t min_addr){
    if(!initialized||!frames||free_frames<frames)return 0;
    uint32_t f=(uint32_t)((min_addr+PAGE_SIZE-1)>>PAGE_SHIFT); if(f<256)f=256;
    uint32_t run=0,start=0;
    for(;f<FRAME_LIMIT;f++){
        if(frame_used(f)){run=0;continue;}
        if(!run)start=f;
        if(++run==frames){
            for(uint32_t i=0;i<frames;i++)set_frame(start+i,1);
            return (uint64_t)start*PAGE_SIZE;
        }
    }
    return 0;
}

void page_free_frame(uint64_t address){
    if(!initialized||(address&(PAGE_SIZE-1))||address<0x100000ULL||
       address>=0x100000000ULL)return;
    set_frame((uint32_t)(address>>PAGE_SHIFT),0);
}

uint32_t page_allocator_free_count(void){return free_frames;}
uint32_t page_allocator_total_count(void){return total_frames;}
uint64_t page_allocator_detected_kb(void){return detected_kb;}
