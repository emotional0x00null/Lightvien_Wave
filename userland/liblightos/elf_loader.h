/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_USERLAND_ELF_LOADER_H
#define LIGHTOS_USERLAND_ELF_LOADER_H

#include <stdint.h>

typedef struct {
    void*  image_base;
    uint64_t image_size;
    void*  entry;
    void (*fini)(void);
    void (**fini_array)(void);
    uint64_t fini_count;
} lightos_elf_module;

/* Loads a self-contained x86-64 ET_DYN image from CandleFS. Supports PT_LOAD,
 * PT_DYNAMIC, RELA/PLT RELA and packed relative RELR relocations, plus a
 * limited set of local-symbol relocation types. External dependencies,
 * unresolved strong symbols and dynamic TLS are not supported yet. */
int lightos_load_et_dyn(const char* path,lightos_elf_module* module);
void lightos_unload_et_dyn(lightos_elf_module* module);

#endif
