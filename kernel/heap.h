/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_HEAP_H
#define LIGHTOS_HEAP_H
/*
 * kernel/heap.h — LightOS'un ilk GERÇEK, değişken-boyutlu bellek ayırıcısı.
 * ============================================================================
 * Projenin başından beri (bkz. apps/taskman.h'deki kendi yorumu: "proje
 * genelinde malloc/new hiç kullanılmıyor") HİÇBİR YERDE dinamik bellek
 * ayırma yoktu — her şey sabit boyutlu statik diziler. Bu basit/güvenli ama
 * gerçek bir "modern kernel" için eksik olan temel bir parça: değişken
 * boyutlu, çalışma zamanında istenen kadar bellek ayırabilme yeteneği.
 *
 * Tasarım (kasıtlı olarak basit tutuldu, v1):
 *   - Her "sayfa" (page_alloc_frame()'den alınan 4 KiB'lık bir fiziksel
 *     çerçeve — mevcut kernel'de fiziksel adresler zaten identity-mapped,
 *     bkz. kernel/pm/page_alloc.h'nin kendi yorumu) kendi içinde, adres
 *     sırasına göre tek yönlü bağlı bir blok listesine (HeapBlock) bölünür.
 *   - kmalloc(): sayfalar arasında first-fit arar; blok gerekenden çok
 *     büyükse SPLIT eder (kalanı yeni bir boş blok yapar); hiçbir sayfada
 *     yer yoksa page_alloc_frame() ile yeni bir sayfa ister.
 *   - kfree(): bloğu boş işaretler, AYNI SAYFA içindeki komşu boş bloklarla
 *     COALESCE (birleştirme) yapar (parçalanmayı azaltmak için).
 *   - Sayfa büyüklüğünü (4 KiB - overhead) aşan tek seferlik istekler bu v1
 *     tasarımında desteklenmiyor (nullptr döner) — bu bilinen bir sınır,
 *     "büyük nesneler için ayrı bir sayfa zinciri" sonraki adım olabilir.
 *
 * Bu dosya, page_alloc_frame()'e olan bağımlılığı bir fonksiyon işaretçisi
 * ARACILIĞIYLA alır (HeapPageSource) — böylece gerçek kernel'den tamamen
 * bağımsız olarak, host makinede (gerçek bir mock sayfa kaynağıyla) uçtan
 * uca test edilebiliyor; kernel/sched.h ve lang/firelight.h'de izlenen aynı
 * "önce host'ta kanıtla" yaklaşımı.
 */
#include <stdint.h>

static const uint32_t HEAP_PAGE_SIZE = 4096;
static const uint32_t HEAP_MAGIC_USED = 0x4C48454Au; /* 'LHEJ' */
static const uint32_t HEAP_MAGIC_FREE = 0x4C484546u; /* 'LHEF' */

struct HeapBlock {
    uint32_t    magic;  /* bozulma / double-free tespiti için */
    uint32_t    size;   /* kullanılabilir (payload) bayt sayısı, header hariç */
    bool        free;
    HeapBlock*  next;   /* AYNI SAYFA içindeki bir sonraki blok (adres sırasıyla) */
};

struct HeapPageHdr {
    HeapBlock*   first_block;
    HeapPageHdr* next_page;
};

/* kernel ortamında page_alloc_frame()'i saracak gerçek fonksiyon; testte
 * mock bir sürümle değiştirilir. Dönüş: sayfanın başlangıç adresi (4 KiB
 * hizalı), ya da bellek bittiyse 0. */
typedef uint64_t (*HeapPageSource)();

struct Heap {
    HeapPageHdr*   pages;
    HeapPageSource get_page;
    uint32_t       bytes_in_use;   /* istatistik: şu an kullanımda olan payload baytları */
    uint32_t       bytes_reserved; /* istatistik: toplam ayrılmış (sayfalardan gelen) bayt */

    void Init(HeapPageSource src){
        pages=nullptr; get_page=src; bytes_in_use=0; bytes_reserved=0;
    }

    static uint32_t AlignUp8(uint32_t n){ return (n+7u)&~7u; }

    /* Yeni bir sayfa alıp TEK, büyük bir boş blok olarak kurar, sayfa
     * listesine ekler. Başarısızsa false döner (bellek bitmiş demektir). */
    bool GrowByOnePage(){
        uint64_t addr=get_page();
        if(!addr) return false;
        HeapPageHdr* ph=(HeapPageHdr*)(uintptr_t)addr;
        HeapBlock* b=(HeapBlock*)(ph+1);
        uint32_t avail=HEAP_PAGE_SIZE-(uint32_t)sizeof(HeapPageHdr)-(uint32_t)sizeof(HeapBlock);
        b->magic=HEAP_MAGIC_FREE; b->size=avail; b->free=true; b->next=nullptr;
        ph->first_block=b; ph->next_page=pages;
        pages=ph;
        bytes_reserved+=HEAP_PAGE_SIZE;
        return true;
    }

    void* Malloc(uint32_t size){
        if(size==0) return nullptr;
        size=AlignUp8(size);
        /* Tek bir sayfanın taşıyabileceğinden büyük istekler v1'de
         * desteklenmiyor (bkz. dosya başı yorumu) — sessizce nullptr. */
        uint32_t max_in_page=HEAP_PAGE_SIZE-(uint32_t)sizeof(HeapPageHdr)-(uint32_t)sizeof(HeapBlock);
        if(size>max_in_page) return nullptr;

        for(int attempt=0;attempt<2;attempt++){
            for(HeapPageHdr* ph=pages; ph; ph=ph->next_page){
                for(HeapBlock* b=ph->first_block; b; b=b->next){
                    if(!b->free || b->size<size) continue;
                    /* Yeterince büyükse SPLIT et: kalanı yeni bir boş blok yap. */
                    uint32_t remaining = b->size - size;
                    if(remaining >= sizeof(HeapBlock)+8){
                        uint8_t* payload_end=(uint8_t*)(b+1)+size;
                        HeapBlock* nb=(HeapBlock*)payload_end;
                        nb->magic=HEAP_MAGIC_FREE;
                        nb->size=remaining-(uint32_t)sizeof(HeapBlock);
                        nb->free=true;
                        nb->next=b->next;
                        b->next=nb;
                        b->size=size;
                    }
                    b->free=false; b->magic=HEAP_MAGIC_USED;
                    bytes_in_use+=b->size;
                    return (void*)(b+1);
                }
            }
            /* Hiçbir sayfada yer yoktu — yeni bir sayfa alıp tekrar dene
             * (en fazla bir kez; 2. turda da başarısız olursa bellek
             * gerçekten bitmiş demektir). */
            if(attempt==0 && !GrowByOnePage()) break;
        }
        return nullptr; /* bellek bitti */
    }

    void Free(void* ptr){
        if(!ptr) return;
        HeapBlock* b=((HeapBlock*)ptr)-1;
        if(b->magic==HEAP_MAGIC_FREE){
            /* Double-free ya da bozuk bir işaretçi — kernel panic yerine
             * (henüz bir panic altyapısı entegre etmedik) sessizce
             * yoksayıyoruz; bu en azından bellek bozulmasını önlüyor.
             * TODO: bsod.h'ye bağlanıp gerçek bir panic'e çevrilebilir. */
            return;
        }
        if(b->magic!=HEAP_MAGIC_USED) return; /* bozuk işaretçi, dokunma */
        bytes_in_use-=b->size;
        b->free=true; b->magic=HEAP_MAGIC_FREE;

        /* Coalesce: bu bloğun bulunduğu sayfadaki TÜM ardışık boş
         * blokları birleştir (basit ama doğru — v1 kapsamında O(n) sayfa
         * taraması kabul edilebilir). */
        for(HeapPageHdr* ph=pages; ph; ph=ph->next_page){
            bool in_this_page=false;
            for(HeapBlock* bb=ph->first_block; bb; bb=bb->next) if(bb==b){ in_this_page=true; break; }
            if(!in_this_page) continue;
            for(HeapBlock* cur=ph->first_block; cur && cur->next; ){
                uint8_t* expected_next=(uint8_t*)(cur+1)+cur->size;
                if(cur->free && cur->next->free && (uint8_t*)cur->next==expected_next){
                    cur->size += (uint32_t)sizeof(HeapBlock) + cur->next->size;
                    cur->next = cur->next->next;
                    /* aynı cur'dan devam et: belki bir sonrakiyle de birleşir */
                } else {
                    cur=cur->next;
                }
            }
            break;
        }
    }
};

#endif
