/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_PAGE_ALLOC_H
#define LIGHTOS_PAGE_ALLOC_H
#include <stdint.h>

/* Physical page frames are identity mapped by the current bootstrap kernel.
 * Frame zero is reserved; zero means allocation failure. */
#ifdef __cplusplus
extern "C" {
#endif
void page_allocator_init(uint32_t mmap_addr,uint32_t mmap_length,
                         uint32_t mem_upper_kb);
void page_allocator_reserve(uint64_t address,uint64_t length);
uint64_t page_alloc_frame(void);
uint64_t page_alloc_contig(uint32_t frames,uint64_t min_addr); /* contiguous run at/above min_addr, 0 on failure */
void page_free_frame(uint64_t address);
uint32_t page_allocator_free_count(void);
uint64_t page_allocator_detected_kb(void); /* total usable RAM from the firmware memory map (any address) */
uint32_t page_allocator_total_count(void); /* init sırasında serbest bırakılan toplam, gerçek kullanılabilir RAM */
#ifdef __cplusplus
}
#endif

#endif
