/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "elf_loader.h"
#include "stdlib.h"
#include "syscall.h"
#include <stddef.h>
#include <stdint.h>

#define ELF_PAGE_SIZE 4096u
#define ELF_ET_DYN 3u
#define ELF_EM_X86_64 62u
#define ELF_PT_LOAD 1u
#define ELF_PT_DYNAMIC 2u
#define ELF_PF_X 1u
#define ELF_PF_W 2u
#define ELF_PF_R 4u
#define ELF_DT_NULL 0
#define ELF_DT_NEEDED 1
#define ELF_DT_PLTRELSZ 2
#define ELF_DT_PLTREL 20
#define ELF_DT_JMPREL 23
#define ELF_DT_HASH 4
#define ELF_DT_SYMTAB 6
#define ELF_DT_RELA 7
#define ELF_DT_RELASZ 8
#define ELF_DT_RELAENT 9
#define ELF_DT_SYMENT 11
#define ELF_DT_GNU_HASH 0x6ffffef5
#define ELF_DT_INIT 12
#define ELF_DT_REL 17
#define ELF_DT_RELSZ 18
#define ELF_DT_FINI 13
#define ELF_DT_INIT_ARRAY 25
#define ELF_DT_FINI_ARRAY 26
#define ELF_DT_INIT_ARRAYSZ 27
#define ELF_DT_FINI_ARRAYSZ 28
#define ELF_DT_RELR 36
#define ELF_DT_RELRSZ 35
#define ELF_R_X86_64_NONE 0u
#define ELF_R_X86_64_64 1u
#define ELF_R_X86_64_PC32 2u
#define ELF_R_X86_64_32 10u
#define ELF_R_X86_64_32S 11u
#define ELF_R_X86_64_GLOB_DAT 6u
#define ELF_R_X86_64_JUMP_SLOT 7u
#define ELF_R_X86_64_RELATIVE 8u
#define ELF_SHN_UNDEF 0u
#define ELF_SHN_ABS 0xfff1u
#define ELF_STB_WEAK 2u
#define ELF_RELRENT 8u
#define ELF_MAX_PHDRS 128u
#define ELF_MAX_IMAGE_SIZE (64u*1024u*1024u)

typedef struct {
    uint8_t ident[16];
    uint16_t type,machine;
    uint32_t version;
    uint64_t entry,phoff,shoff;
    uint32_t flags;
    uint16_t ehsize,phentsize,phnum,shentsize,shnum,shstrndx;
} Elf64Header;

typedef struct {
    uint32_t type,flags;
    uint64_t offset,vaddr,paddr,filesz,memsz,align;
} Elf64ProgramHeader;

typedef struct { int64_t tag; uint64_t value; } Elf64Dynamic;
typedef struct { uint64_t offset,info; int64_t addend; } Elf64Rela;
typedef struct { uint32_t name; uint8_t info,other; uint16_t shndx; uint64_t value,size; } Elf64Symbol;
typedef char elf64_header_size_check[(sizeof(Elf64Header)==64)?1:-1];
typedef char elf64_program_header_size_check[(sizeof(Elf64ProgramHeader)==56)?1:-1];
typedef char elf64_dynamic_size_check[(sizeof(Elf64Dynamic)==16)?1:-1];
typedef char elf64_rela_size_check[(sizeof(Elf64Rela)==24)?1:-1];
typedef char elf64_symbol_size_check[(sizeof(Elf64Symbol)==24)?1:-1];

static uint64_t page_down(uint64_t value){ return value&~((uint64_t)ELF_PAGE_SIZE-1); }
static int page_up(uint64_t value,uint64_t* out){
    if(value>UINT64_MAX-(ELF_PAGE_SIZE-1u)) return 0;
    *out=(value+ELF_PAGE_SIZE-1u)&~((uint64_t)ELF_PAGE_SIZE-1u);
    return 1;
}
static int span_contains(uint64_t low,uint64_t span,uint64_t address,uint64_t bytes){
    if(address<low || bytes>span) return 0;
    return address-low<=span-bytes;
}
static int read_exact(long fd,void* dst,uint64_t length){
    uint8_t* out=(uint8_t*)dst;
    while(length){
        unsigned long part=length>4096u?4096u:(unsigned long)length;
        long got=lightos_read(fd,out,part);
        if(got<=0 || (unsigned long)got>part) return 0;
        out+=(unsigned long)got;
        length-=(uint64_t)got;
    }
    return 1;
}
static int seek_to(long fd,uint64_t offset){
    if(offset>(uint64_t)INT64_MAX) return 0;
    return lightos_seek(fd,(long)offset,0)>=0;
}
static int executable_address(uint64_t low,uint64_t page_count,const uint8_t* perms,uint64_t address){
    if(address<low) return 0;
    uint64_t page=(address-low)/ELF_PAGE_SIZE;
    return page<page_count && (perms[page]&LIGHTOS_PROT_EXEC)!=0;
}
static int readable_range(uint64_t low,uint64_t page_count,const uint8_t* perms,
                          uint64_t address,uint64_t bytes){
    if(!bytes || address<low || address>UINT64_MAX-(bytes-1)) return 0;
    uint64_t last=address+bytes-1;
    uint64_t first_page=(address-low)/ELF_PAGE_SIZE;
    uint64_t last_page=(last-low)/ELF_PAGE_SIZE;
    if(last_page>=page_count) return 0;
    for(uint64_t p=first_page;p<=last_page;p++)
        if(!(perms[p]&LIGHTOS_PROT_READ)) return 0;
    return 1;
}
static int apply_relr_target(uint64_t low,uint64_t image_size,uint64_t page_count,
                             const uint8_t* perms,uint64_t bias,uint64_t where){
    if(!span_contains(low,image_size,where,sizeof(uint64_t))) return 0;
    uint64_t page=(where-low)/ELF_PAGE_SIZE;
    if(page>=page_count || !(perms[page]&LIGHTOS_PROT_WRITE)) return 0;
    if(((where-low)&(ELF_PAGE_SIZE-1u))+sizeof(uint64_t)>ELF_PAGE_SIZE &&
       (page+1>=page_count || !(perms[page+1]&LIGHTOS_PROT_WRITE))) return 0;
    uint64_t* target=(uint64_t*)(uintptr_t)(bias+where);
    uint64_t addend=*target;
    if(addend<low || addend-low>=image_size) return 0;
    *target=bias+addend;
    return 1;
}
static int apply_rela_table(uint64_t low,uint64_t image_size,uint64_t page_count,
                            const uint8_t* perms,uint64_t bias,uint64_t rela_va,
                            uint64_t rela_size,uint64_t symtab_va,uint64_t symbol_count){
    if(!rela_size) return 1;
    if(rela_size%sizeof(Elf64Rela) ||
       !span_contains(low,image_size,rela_va,rela_size) ||
       !readable_range(low,page_count,perms,rela_va,rela_size)) return 0;
    Elf64Rela* relas=(Elf64Rela*)(uintptr_t)(bias+rela_va);
    uint64_t count=rela_size/sizeof(Elf64Rela);
    for(uint64_t i=0;i<count;i++){
        uint32_t type=(uint32_t)relas[i].info;
        uint32_t symbol=(uint32_t)(relas[i].info>>32);
        if(type==ELF_R_X86_64_NONE) continue;
        uint64_t width=(type==ELF_R_X86_64_32 || type==ELF_R_X86_64_32S ||
                        type==ELF_R_X86_64_PC32)?4:8;
        if((type!=ELF_R_X86_64_RELATIVE && type!=ELF_R_X86_64_64 &&
            type!=ELF_R_X86_64_GLOB_DAT && type!=ELF_R_X86_64_JUMP_SLOT &&
            type!=ELF_R_X86_64_PC32 && type!=ELF_R_X86_64_32 &&
            type!=ELF_R_X86_64_32S) ||
           !span_contains(low,image_size,relas[i].offset,width)) return 0;
        uint64_t target_page=(relas[i].offset-low)/ELF_PAGE_SIZE;
        if(target_page>=page_count || !(perms[target_page]&LIGHTOS_PROT_WRITE)) return 0;
        if(((relas[i].offset-low)&(ELF_PAGE_SIZE-1u))+width>ELF_PAGE_SIZE &&
           (target_page+1>=page_count || !(perms[target_page+1]&LIGHTOS_PROT_WRITE))) return 0;
        uint64_t relocated;
        if(type==ELF_R_X86_64_RELATIVE){
            if(symbol || relas[i].addend<0 || (uint64_t)relas[i].addend<low ||
               (uint64_t)relas[i].addend-low>=image_size) return 0;
            relocated=bias+(uint64_t)relas[i].addend;
        } else {
            if(!symtab_va || !symbol || symbol>=symbol_count) return 0;
            Elf64Symbol* sym=&((Elf64Symbol*)(uintptr_t)(bias+symtab_va))[symbol];
            if(sym->shndx==ELF_SHN_UNDEF){
                if((sym->info>>4)!=ELF_STB_WEAK) return 0;
                relocated=(uint64_t)relas[i].addend;
            } else if(sym->shndx==ELF_SHN_ABS){
                relocated=sym->value+(uint64_t)relas[i].addend;
            } else {
                if(sym->value<low || sym->value-low>=image_size) return 0;
                relocated=bias+sym->value+(uint64_t)relas[i].addend;
            }
            if(type==ELF_R_X86_64_PC32){
                int64_t delta=(int64_t)relocated-(int64_t)(bias+relas[i].offset);
                if(delta<INT32_MIN || delta>INT32_MAX) return 0;
                *(int32_t*)(uintptr_t)(bias+relas[i].offset)=(int32_t)delta;
                continue;
            }
            if(type==ELF_R_X86_64_32 && relocated>UINT32_MAX) return 0;
            if(type==ELF_R_X86_64_32S &&
               ((int64_t)relocated<INT32_MIN || (int64_t)relocated>INT32_MAX)) return 0;
        }
        if(type==ELF_R_X86_64_32)
            *(uint32_t*)(uintptr_t)(bias+relas[i].offset)=(uint32_t)relocated;
        else if(type==ELF_R_X86_64_32S)
            *(int32_t*)(uintptr_t)(bias+relas[i].offset)=(int32_t)relocated;
        else
            *(uint64_t*)(uintptr_t)(bias+relas[i].offset)=relocated;
    }
    return 1;
}

int lightos_load_et_dyn(const char* path,lightos_elf_module* module){
    if(!path || !module) return -1;
    module->image_base=0; module->image_size=0; module->entry=0;
    module->fini=0; module->fini_array=0; module->fini_count=0;
    long fd=lightos_open(path,LIGHTOS_OPEN_READ);
    if(fd<0) return -1;
    int result=-1;
    void* phdr_buffer=0;
    uint8_t* page_perms=0;
    void* image=0;
    uint64_t image_size=0,low=0,high=0,bias=0,max_align=ELF_PAGE_SIZE;
    lightos_stat st;
    Elf64Header header;
    Elf64ProgramHeader* phdrs=0;
    int dynamic_index=-1;

    if(lightos_fstat(fd,&st)<0 || st.mode!=0x8000u ||
       st.size<sizeof(header) || st.size>UINT32_MAX) goto cleanup;
    if(!seek_to(fd,0) || !read_exact(fd,&header,sizeof(header))) goto cleanup;
    if(header.ident[0]!=0x7f || header.ident[1]!='E' || header.ident[2]!='L' ||
       header.ident[3]!='F' || header.ident[4]!=2 || header.ident[5]!=1 ||
       header.ident[6]!=1 || header.type!=ELF_ET_DYN ||
       header.machine!=ELF_EM_X86_64 || header.version!=1 ||
       header.ehsize!=sizeof(header) || header.phentsize!=sizeof(Elf64ProgramHeader) ||
       !header.phnum || header.phnum>ELF_MAX_PHDRS) goto cleanup;
    uint64_t phdr_bytes=(uint64_t)header.phnum*sizeof(Elf64ProgramHeader);
    if(header.phoff>st.size || phdr_bytes>st.size-header.phoff) goto cleanup;
    phdr_buffer=malloc((size_t)phdr_bytes);
    if(!phdr_buffer || !seek_to(fd,header.phoff) || !read_exact(fd,phdr_buffer,phdr_bytes)) goto cleanup;
    phdrs=(Elf64ProgramHeader*)phdr_buffer;

    low=UINT64_MAX; high=0;
    for(uint16_t i=0;i<header.phnum;i++){
        Elf64ProgramHeader* ph=&phdrs[i];
        if(ph->type==ELF_PT_DYNAMIC){
            if(dynamic_index>=0) goto cleanup;
            dynamic_index=(int)i;
        }
        if(ph->type!=ELF_PT_LOAD || !ph->memsz) continue;
        if(ph->filesz>ph->memsz || ph->offset>st.size || ph->filesz>st.size-ph->offset ||
           ph->vaddr>UINT64_MAX-ph->memsz) goto cleanup;
        if(ph->align>1 && ((ph->align&(ph->align-1)) ||
           (ph->vaddr&(ph->align-1))!=(ph->offset&(ph->align-1)))) goto cleanup;
        if(ph->align>max_align) max_align=ph->align;
        if((ph->vaddr&(ELF_PAGE_SIZE-1u))!=(ph->offset&(ELF_PAGE_SIZE-1u))) goto cleanup;
        uint64_t seg_low=page_down(ph->vaddr),seg_high;
        if(!page_up(ph->vaddr+ph->memsz,&seg_high)) goto cleanup;
        if(seg_low<low) low=seg_low;
        if(seg_high>high) high=seg_high;
    }
    if(low==UINT64_MAX || high<=low || high-low>ELF_MAX_IMAGE_SIZE || high>0x40000000ULL)
        goto cleanup;
    image_size=high-low;
    uint64_t page_count=image_size/ELF_PAGE_SIZE;
    page_perms=(uint8_t*)calloc((size_t)page_count,1);
    if(!page_perms) goto cleanup;
    for(uint16_t i=0;i<header.phnum;i++){
        Elf64ProgramHeader* ph=&phdrs[i];
        if(ph->type!=ELF_PT_LOAD || !ph->memsz) continue;
        uint8_t prot=0;
        if(ph->flags&ELF_PF_R) prot|=LIGHTOS_PROT_READ;
        if(ph->flags&ELF_PF_W) prot|=LIGHTOS_PROT_WRITE;
        if(ph->flags&ELF_PF_X) prot|=LIGHTOS_PROT_EXEC;
        if(prot&(LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC)) prot|=LIGHTOS_PROT_READ;
        uint64_t first=(page_down(ph->vaddr)-low)/ELF_PAGE_SIZE,end;
        if(!page_up(ph->vaddr+ph->memsz,&end)) goto cleanup;
        end=(end-low)/ELF_PAGE_SIZE;
        if(first>page_count || end>page_count || end<first) goto cleanup;
        for(uint64_t p=first;p<end;p++){
            page_perms[p]|=prot;
            if((page_perms[p]&(LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC))==
               (LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC)) goto cleanup;
        }
    }

    image=lightos_mmap((unsigned long)image_size);
    if(!image) goto cleanup;
    uintptr_t image_addr=(uintptr_t)image;
    if(image_addr<low || (image_addr&(max_align-1))!=(low&(max_align-1))) goto cleanup;
    bias=(uint64_t)image_addr-low;
    for(uint16_t i=0;i<header.phnum;i++){
        Elf64ProgramHeader* ph=&phdrs[i];
        if(ph->type!=ELF_PT_LOAD || !ph->filesz) continue;
        if(!span_contains(low,image_size,ph->vaddr,ph->filesz)) goto cleanup;
        uint8_t* destination=(uint8_t*)(uintptr_t)(bias+ph->vaddr);
        if(!seek_to(fd,ph->offset) || !read_exact(fd,destination,ph->filesz)) goto cleanup;
    }

    uint64_t rela_va=0,rela_size=0,rela_ent=0,pltrel_size=0,pltrel_va=0,pltrel_format=0,rel_size=0;
    int has_jmprel=0,has_pltrelsz=0,has_pltrel_format=0;
    uint64_t relr_va=0,relr_size=0,relr_ent=0;
    int has_relr=0,has_relrsz=0,has_relrent=0;
    uint64_t symtab_va=0,syment=0,hash_va=0,gnu_hash_va=0,symbol_count=0;
    uint64_t init_va=0,fini_va=0,init_array_va=0,init_array_size=0;
    uint64_t fini_array_va=0,fini_array_size=0;
    Elf64Dynamic* dynamic=0; uint64_t dynamic_count=0;
    if(dynamic_index>=0){
        Elf64ProgramHeader* d=&phdrs[dynamic_index];
        if(d->memsz<sizeof(Elf64Dynamic) || !span_contains(low,image_size,d->vaddr,d->memsz) ||
           !readable_range(low,page_count,page_perms,d->vaddr,d->memsz)) goto cleanup;
        dynamic=(Elf64Dynamic*)(uintptr_t)(bias+d->vaddr);
        dynamic_count=d->memsz/sizeof(Elf64Dynamic);
        int terminated=0;
        for(uint64_t i=0;i<dynamic_count;i++){
            switch(dynamic[i].tag){
            case ELF_DT_NULL: terminated=1; i=dynamic_count; break;
            case ELF_DT_NEEDED: goto cleanup;
            case ELF_DT_HASH: hash_va=dynamic[i].value; break;
            case ELF_DT_GNU_HASH: gnu_hash_va=dynamic[i].value; break;
            case ELF_DT_SYMTAB: symtab_va=dynamic[i].value; break;
            case ELF_DT_RELA: rela_va=dynamic[i].value; break;
            case ELF_DT_RELASZ: rela_size=dynamic[i].value; break;
            case ELF_DT_RELAENT: rela_ent=dynamic[i].value; break;
            case ELF_DT_JMPREL: pltrel_va=dynamic[i].value; has_jmprel=1; break;
            case ELF_DT_PLTREL: pltrel_format=dynamic[i].value; has_pltrel_format=1; break;
            case ELF_DT_SYMENT: syment=dynamic[i].value; break;
            case ELF_DT_INIT: init_va=dynamic[i].value; break;
            case ELF_DT_FINI: fini_va=dynamic[i].value; break;
            case ELF_DT_INIT_ARRAY: init_array_va=dynamic[i].value; break;
            case ELF_DT_INIT_ARRAYSZ: init_array_size=dynamic[i].value; break;
            case ELF_DT_FINI_ARRAY: fini_array_va=dynamic[i].value; break;
            case ELF_DT_FINI_ARRAYSZ: fini_array_size=dynamic[i].value; break;
            case ELF_DT_PLTRELSZ: pltrel_size=dynamic[i].value; has_pltrelsz=1; break;
            case ELF_DT_REL: case ELF_DT_RELSZ: rel_size=dynamic[i].value?dynamic[i].value:1; break;
            case ELF_DT_RELR: relr_va=dynamic[i].value; has_relr=1; break;
            case ELF_DT_RELRSZ: relr_size=dynamic[i].value; has_relrsz=1; break;
            case 37: relr_ent=dynamic[i].value; has_relrent=1; break; /* DT_RELRENT */
            default: break;
            }
        }
        if(!terminated || rel_size) goto cleanup;
    }
    if((has_jmprel || has_pltrelsz || has_pltrel_format) &&
       (!has_jmprel || !has_pltrelsz || !has_pltrel_format || pltrel_format!=ELF_DT_RELA)) goto cleanup;
    if(rela_size || pltrel_size){
        if(!symtab_va || syment!=sizeof(Elf64Symbol)) goto cleanup;
        if(hash_va){
            if(!readable_range(low,page_count,page_perms,hash_va,8)) goto cleanup;
            uint32_t* hash=(uint32_t*)(uintptr_t)(bias+hash_va);
            symbol_count=hash[1]; /* SysV nchain bounds .dynsym indices. */
            uint64_t hash_bytes=8ULL+4ULL*((uint64_t)hash[0]+symbol_count);
            if(!span_contains(low,image_size,hash_va,hash_bytes) ||
               !readable_range(low,page_count,page_perms,hash_va,hash_bytes)) goto cleanup;
        } else if(gnu_hash_va){
            if(!readable_range(low,page_count,page_perms,gnu_hash_va,16)) goto cleanup;
            uint32_t* gh=(uint32_t*)(uintptr_t)(bias+gnu_hash_va);
            uint64_t buckets=gh[0],symoff=gh[1],bloom=gh[2];
            uint64_t buckets_va=gnu_hash_va+16+bloom*sizeof(uint64_t);
            uint64_t chains_va=buckets_va+buckets*sizeof(uint32_t);
            if(!buckets || !bloom || !span_contains(low,image_size,gnu_hash_va,16) ||
               !span_contains(low,image_size,buckets_va,buckets*sizeof(uint32_t)) ||
               !readable_range(low,page_count,page_perms,gnu_hash_va,16+bloom*sizeof(uint64_t)+buckets*sizeof(uint32_t))) goto cleanup;
            symbol_count=symoff;
            uint32_t* bucket=(uint32_t*)(uintptr_t)(bias+buckets_va);
            for(uint64_t b=0;b<buckets;b++){
                uint64_t index=bucket[b];
                if(index<symoff) continue;
                for(;;index++){
                    uint64_t chain_index=index-symoff;
                    if(index>=image_size/sizeof(Elf64Symbol) || chain_index>=image_size/sizeof(uint32_t)) goto cleanup;
                    uint64_t chain_va=chains_va+chain_index*sizeof(uint32_t);
                    if(!span_contains(low,image_size,chain_va,sizeof(uint32_t)) ||
                       !readable_range(low,page_count,page_perms,chain_va,sizeof(uint32_t))) goto cleanup;
                    uint32_t chain=*(uint32_t*)(uintptr_t)(bias+chain_va);
                    if(index+1>symbol_count) symbol_count=index+1;
                    if(chain&1u) break;
                }
            }
        } else goto cleanup;
        if(!symbol_count || symbol_count>image_size/sizeof(Elf64Symbol) ||
           !span_contains(low,image_size,symtab_va,symbol_count*sizeof(Elf64Symbol)) ||
           !readable_range(low,page_count,page_perms,symtab_va,symbol_count*sizeof(Elf64Symbol))) goto cleanup;
    }
    if((rela_size && rela_ent!=sizeof(Elf64Rela)) ||
       !apply_rela_table(low,image_size,page_count,page_perms,bias,rela_va,rela_size,symtab_va,symbol_count) ||
       !apply_rela_table(low,image_size,page_count,page_perms,bias,pltrel_va,pltrel_size,symtab_va,symbol_count)) goto cleanup;
    if(has_relr || has_relrsz || has_relrent){
        if(!has_relr || !has_relrsz || !has_relrent) goto cleanup;
        if(relr_ent!=ELF_RELRENT || relr_size%ELF_RELRENT ||
           (relr_size && (!span_contains(low,image_size,relr_va,relr_size) ||
                          !readable_range(low,page_count,page_perms,relr_va,relr_size)))) goto cleanup;
        uint64_t* entries=(uint64_t*)(uintptr_t)(bias+relr_va);
        uint64_t count=relr_size/ELF_RELRENT,where=0;
        for(uint64_t i=0;i<count;i++){
            uint64_t entry=entries[i];
            if(!(entry&1u)){
                where=entry;
                if(!apply_relr_target(low,image_size,page_count,page_perms,bias,where) ||
                   where>UINT64_MAX-ELF_RELRENT) goto cleanup;
                where+=ELF_RELRENT;
            } else {
                for(uint32_t bit=1;bit<64;bit++) if(entry&(1ULL<<bit)){
                    uint64_t offset=(uint64_t)(bit-1)*ELF_RELRENT;
                    if(where>UINT64_MAX-offset ||
                       !apply_relr_target(low,image_size,page_count,page_perms,bias,where+offset)) goto cleanup;
                }
                if(where>UINT64_MAX-63ULL*ELF_RELRENT) goto cleanup;
                where+=63ULL*ELF_RELRENT;
            }
        }
    }

    if(lightos_mprotect(image,(unsigned long)image_size,LIGHTOS_PROT_NONE)<0) goto cleanup;
    for(uint64_t first=0;first<page_count;){
        uint8_t prot=page_perms[first];
        uint64_t end=first+1;
        while(end<page_count && page_perms[end]==prot) end++;
        if(prot && lightos_mprotect((uint8_t*)image+first*ELF_PAGE_SIZE,
                                    (unsigned long)((end-first)*ELF_PAGE_SIZE),prot)<0)
            goto cleanup;
        first=end;
    }
    if((init_va && (!span_contains(low,image_size,init_va,1) ||
                    !executable_address(low,page_count,page_perms,init_va))) ||
       (fini_va && (!span_contains(low,image_size,fini_va,1) ||
                    !executable_address(low,page_count,page_perms,fini_va))) ||
       init_array_size%sizeof(uint64_t) || fini_array_size%sizeof(uint64_t) ||
       (init_array_size && !readable_range(low,page_count,page_perms,init_array_va,init_array_size)) ||
       (fini_array_size && !readable_range(low,page_count,page_perms,fini_array_va,fini_array_size))) goto cleanup;
    if(header.entry<low || header.entry>=high ||
       !executable_address(low,page_count,page_perms,header.entry)) goto cleanup;
    uint64_t init_count=init_array_size/sizeof(uint64_t);
    uint64_t fini_count=fini_array_size/sizeof(uint64_t);
    uint64_t* init_array=init_array_size?(uint64_t*)(uintptr_t)(bias+init_array_va):0;
    uint64_t* fini_array=fini_array_size?(uint64_t*)(uintptr_t)(bias+fini_array_va):0;
    for(uint64_t i=0;i<init_count;i++) if(init_array[i] &&
       !executable_address(low,page_count,page_perms,init_array[i])) goto cleanup;
    for(uint64_t i=0;i<fini_count;i++) if(fini_array[i] &&
       !executable_address(low,page_count,page_perms,fini_array[i])) goto cleanup;
    if(init_va) ((void(*)(void))(uintptr_t)(bias+init_va))();
    for(uint64_t i=0;i<init_count;i++) if(init_array[i])
        ((void(*)(void))(uintptr_t)init_array[i])();
    module->image_base=image;
    module->image_size=image_size;
    module->entry=(void*)(uintptr_t)(bias+header.entry);
    module->fini=fini_va?(void(*)(void))(uintptr_t)(bias+fini_va):0;
    module->fini_array=(void(**)(void))fini_array;
    module->fini_count=fini_count;
    image=0;
    result=0;

cleanup:
    if(image) (void)lightos_munmap(image,(unsigned long)image_size);
    if(page_perms) free(page_perms);
    if(phdr_buffer) free(phdr_buffer);
    (void)lightos_close(fd);
    return result;
}

void lightos_unload_et_dyn(lightos_elf_module* module){
    if(!module || !module->image_base) return;
    for(uint64_t i=module->fini_count;i>0;i--)
        if(module->fini_array[i-1]) module->fini_array[i-1]();
    if(module->fini) module->fini();
    (void)lightos_munmap(module->image_base,(unsigned long)module->image_size);
    module->image_base=0; module->image_size=0; module->entry=0;
    module->fini=0; module->fini_array=0; module->fini_count=0;
}
