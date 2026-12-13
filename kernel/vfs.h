/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef VFS_H
#define VFS_H
/*
 * kernel/vfs.h — Lightvien Dosya Sistemi Arayüzü (CandleFS üzerinde)
 * ============================================================================
 * Bu dosyanın dışarıya sunduğu API (VfsNode, VFS, FindChild, MkFile,
 * WriteFile, GetData, nodes[]/node_count alanları) ESKİ "RAM'de düz dizi"
 * VFS ile birebir aynı — shell.cpp, filemgr, notepad, terminal ve
 * diğer ~8 dosya hiç değişmeden çalışmaya devam ediyor.
 *
 * Perde arkasında değişen şey: artık gerçek bir dosya sistemi mimarisi
 * (bkz. kernel/fs/candlefs.h) kullanılıyor — inode tablosu, doğrudan blok
 * işaretçileri, free-space bitmap. RAM'deki nodes[] hâlâ var (hız için,
 * disk her okumada tekrar okunmuyor) ama artık bu bir "cache" — gerçek
 * kaynak diskteki CandleFS yapılarıdır ve candlefs_persist.h bu ikisini
 * birbirine senkronize eder.
 *
 * Bu ayrım şunu sağlıyor: dosyayı KULLANAN kod (Notepad, FileMgr, ...)
 * dosya sisteminin nasıl saklandığından habersiz kalıyor — tıpkı gerçek
 * işletim sistemlerinde uygulamaların ext4 mi FAT32 mi olduğunu bilmesine
 * gerek olmaması gibi.
 */

#include <stdint.h>
#include "fs/candlefs.h"

/* Geriye dönük isimler — eski koddaki VFS_FILE/VFS_DIR/VfsNodeType hâlâ
 * çalışsın diye CandleFS enum'una eşleniyor. */
typedef CfsNodeType VfsNodeType;
#define VFS_FILE CFS_FILE
#define VFS_DIR  CFS_DIR

static const int VFS_NAME_LEN     = CFS_NAME_LEN;
static const int VFS_MAX_NODES    = CFS_MAX_INODES;
static const int VFS_MAX_DATA     = CFS_MAX_FILE_SIZE;   /* artık blok tabanlı, ama eski isim korunuyor */
static const int VFS_MAX_CHILDREN = CFS_MAX_CHILDREN;

/* Eski kod nodes[i].name / .type / .size / .parent / .children / .used
 * alanlarına doğrudan erişiyordu — VfsNode'u CfsInode'un üstüne ince bir
 * takma ad (alias) olarak tanımlıyoruz, alan isimleri birebir aynı. */
struct VfsNode {
    char        name[CFS_NAME_LEN];
    VfsNodeType type;
    uint32_t    size;
    uint32_t    data_offset;   /* artık kullanılmıyor (blok tabanlı depolama),
                                   geriye dönük uyum için duruyor, hep 0 */
    int         parent;
    int         children[CFS_MAX_CHILDREN];
    int         child_count;
    bool        used;

    void Init(const char* n, VfsNodeType t, int par) {
        int i=0; while(n[i]&&i<CFS_NAME_LEN-1){name[i]=n[i];i++;} name[i]=0;
        type=t; size=0; data_offset=0; parent=par;
        child_count=0; used=true;
        for(int j=0;j<CFS_MAX_CHILDREN;j++) children[j]=-1;
    }
};

/* ── VFS: CandleFS motorunu saran, eski API'yi koruyan katman ── */
struct VFS {
    VfsNode  nodes[CFS_MAX_INODES];   /* RAM cache — eski koddaki gibi doğrudan erişilebilir */
    int      node_count;
    uint32_t data_used;               /* artık gerçek anlamı yok (geriye dönük uyum) */

    /* CandleFS'in gerçek durumu: hangi bloklar dolu/boş, ve her inode'un
     * blok listesi. Bunlar nodes[]'un "arkasında" tutuluyor, GetData()
     * gibi fonksiyonlar bunları kullanarak veriyi RAM'de birleştirip
     * eski davranışı (tek bir düz const char* dönmesi) taklit ediyor. */
    uint32_t block_bitmap[CFS_BITMAP_WORDS]; /* 1 bit/blok, 32 blok/uint32_t */
    /* Time Machine: bir blok kaç geri yükleme noktası (snapshot) tarafından
     * tutuluyor. Tutulan blok FreeBlock() ile serbest bırakılamaz; böylece
     * eski içerik, dosya değişse/silinse bile diskte kalır (copy-on-write). */
    uint8_t  snap_hold[CFS_TOTAL_BLOCKS];
    uint32_t inode_blocks[CFS_MAX_INODES][CFS_DIRECT_BLOCKS];
    uint32_t inode_block_count[CFS_MAX_INODES];
    uint16_t inode_map_refs[CFS_MAX_INODES];
    uint16_t inode_open_refs[CFS_MAX_INODES];
    /* Dosya içeriği okuma için tek-dosyalık geçici birleştirme tamponu.
     * GetData() eski kodda "data_pool + offset" şeklinde kalıcı bir
     * pointer döndürüyordu; CandleFS'te veri artık ayrık bloklarda
     * olduğu için okurken bu tampona birleştirip pointer'ını döndürüyoruz.
     * Tek seferde bir dosya okunduğu sürece (mevcut kullanım deseni budur)
     * bu güvenlidir. */
    uint8_t  read_buf[CFS_MAX_FILE_SIZE+1];

    /* ── Bitmap yardımcıları ── */
    bool BlockUsed(uint32_t b){ return (block_bitmap[b/32] >> (b%32)) & 1u; }
    void SetBlockUsed(uint32_t b, bool used_){
        if(used_) block_bitmap[b/32] |= (1u << (b%32));
        else      block_bitmap[b/32] &= ~(1u << (b%32));
    }
    int AllocBlock(){
        for(uint32_t b=0;b<(uint32_t)CFS_TOTAL_BLOCKS;b++)
            if(!BlockUsed(b)){ SetBlockUsed(b,true); return (int)b; }
        return -1; /* disk dolu */
    }
    void FreeBlock(uint32_t b){ if(b<(uint32_t)CFS_TOTAL_BLOCKS&&!snap_hold[b]) SetBlockUsed(b,false); }

    /* Bir inode'un tüm bloklarını serbest bırakır (dosya silinirken ya
     * da içerik değiştirilip yeniden yazılırken eskisi boşa çıkarılır).
     * Eski sistemde bu YOKTU — data_used hiç azalmıyor, disk dolana
     * kadar "sızdırıyordu". */
    void FreeInodeBlocks(int idx){
        for(uint32_t i=0;i<inode_block_count[idx]&&i<CFS_DIRECT_BLOCKS;i++){
            FreeBlock(inode_blocks[idx][i]);
            inode_blocks[idx][i]=CFS_BLOCK_UNUSED;
        }
        inode_block_count[idx]=0;
    }

    void Init() {
        node_count = 0; data_used = 0;
        for(int i=0;i<CFS_MAX_INODES;i++){
            nodes[i].used=false;
            inode_block_count[i]=0;
            inode_map_refs[i]=0;
            inode_open_refs[i]=0;
            for(int j=0;j<CFS_DIRECT_BLOCKS;j++) inode_blocks[i][j]=CFS_BLOCK_UNUSED;
        }
        for(int i=0;i<CFS_BITMAP_WORDS;i++) block_bitmap[i]=0;
        for(int i=0;i<CFS_TOTAL_BLOCKS;i++) snap_hold[i]=0;

        /* Kök dizin: inode 0, isim "#". */
        nodes[0].Init("#", CFS_DIR, -1);
        node_count = 1;

        MkDir(0, "System");
        MkDir(0, "Downloads"); /* kök düzeyinde eski konum — geriye dönük uyumluluk için duruyor */
        int usr  = MkDir(0, "Users");
        MkDir(0, "Apps");
        int temp = MkDir(0, "Temp");
        CreateUserHome(usr, "Default");
        int def_docs = FindChild(FindChild(usr,"Default"), "Documents");
        if(def_docs>=0){
            MkFile(def_docs, "readme.txt", "Welcome to Lightvien Wave!\nThis is your home directory.\n");
            MkFile(def_docs, "notes.txt",  "");
        }
        MkFile(temp, "tmp0.tmp",    "");
        (void)temp;
    }

    /* Bir kullanıcı için standart ev dizini + alt klasörleri oluşturur
     * (Desktop/Documents/Downloads/Pictures/Music/Personalized). parent_users
     * normalde "Users" düğümünün index'i olmalı. İsim zaten varsa (çakışma)
     * -1 döner, aksi halde yeni kullanıcı dizininin index'ini döner. */
    int CreateUserHome(int parent_users, const char* username){
        if(FindChild(parent_users,username)>=0) return -1; /* zaten var */
        int home = MkDir(parent_users, username);
        if(home<0) return -1;
        MkDir(home, "Desktop");
        MkDir(home, "Documents");
        MkDir(home, "Downloads");
        MkDir(home, "Pictures");
        MkDir(home, "Music");
        MkDir(home, "Personalized");
        return home;
    }

    int AllocNode() {
        for(int i=0;i<CFS_MAX_INODES;i++) if(!nodes[i].used) return i;
        return -1;
    }

    int MkDir(int parent, const char* name) {
        int idx = AllocNode(); if(idx<0) return -1;
        nodes[idx].Init(name, CFS_DIR, parent);
        if(parent>=0 && nodes[parent].child_count < CFS_MAX_CHILDREN)
            nodes[parent].children[nodes[parent].child_count++] = idx;
        if(idx >= node_count) node_count = idx+1;
        return idx;
    }

    /* İçeriği verilen inode'a gerçek bloklara bölerek yazar. Önce eski
     * blokları serbest bırakır (varsa), sonra ihtiyaç kadar yeni blok
     * ayırıp içeriği bunlara dağıtır. Disk doluysa (AllocBlock -1
     * dönerse) o ana kadar ayrılan bloklar geri bırakılır ve false
     * döner — yarım yamalak/tutarsız bir dosya bırakılmaz. */
    bool WriteInodeData(int idx, const char* content, int len){
        if(idx<0||idx>=CFS_MAX_INODES||inode_map_refs[idx]) return false;
        FreeInodeBlocks(idx);
        int need = (len + CFS_BLOCK_SIZE - 1) / CFS_BLOCK_SIZE;
        if(need==0) need=1; /* boş dosya bile 1 blok tutar, basitlik için */
        if(need > CFS_DIRECT_BLOCKS) return false; /* CFS_MAX_FILE_SIZE aşıldı */

        uint32_t allocated[CFS_DIRECT_BLOCKS];
        for(int i=0;i<need;i++){
            int b=AllocBlock();
            if(b<0){
                /* Disk dolu: bu ana kadar ayrılanları geri ver */
                for(int j=0;j<i;j++) FreeBlock(allocated[j]);
                return false;
            }
            allocated[i]=(uint32_t)b;
        }
        for(int i=0;i<need;i++){
            inode_blocks[idx][i]=allocated[i];
            int off=i*CFS_BLOCK_SIZE;
            int chunk = len-off; if(chunk>CFS_BLOCK_SIZE) chunk=CFS_BLOCK_SIZE;
            if(chunk>0) WriteBlockContent(allocated[i], content+off, chunk);
        }
        inode_block_count[idx]=(uint32_t)need;
        nodes[idx].size=(uint32_t)len;
        return true;
    }

    /* Blokların gerçek veri baytlarını tutan RAM alanı. Disk kalıcılığı
     * (candlefs_persist.h) bunu diskteki CFS_DATA_LBA bölgesiyle
     * senkronize eder — burada RAM içi hızlı erişim için ayrı tutuluyor. */
    uint8_t block_storage[CFS_TOTAL_BLOCKS][CFS_BLOCK_SIZE];

    void WriteBlockContent(uint32_t block_num, const char* src, int len){
        for(int i=0;i<len;i++) block_storage[block_num][i]=(uint8_t)src[i];
    }

    int MkFile(int parent, const char* name, const char* content) {
        int idx = AllocNode(); if(idx<0) return -1;
        nodes[idx].Init(name, CFS_FILE, parent);
        int len=0; while(content[len]) len++;
        if(!WriteInodeData(idx, content, len)){
            nodes[idx].used=false; /* rollback: disk dolu vb. */
            return -1;
        }
        if(parent>=0 && nodes[parent].child_count < CFS_MAX_CHILDREN)
            nodes[parent].children[nodes[parent].child_count++] = idx;
        if(idx >= node_count) node_count = idx+1;
        return idx;
    }

    /* Bir dosyanın içeriğini yaz (notepad'den) — eskisi gibi tüm içeriği
     * değiştirir, ama artık eski bloklar GERÇEKTEN serbest bırakılıyor. */
    bool WriteFile(int idx, const char* content) {
        if(idx<0||!nodes[idx].used||nodes[idx].type!=CFS_FILE) return false;
        int len=0; while(content[len]) len++;
        if(len > CFS_MAX_FILE_SIZE) len = CFS_MAX_FILE_SIZE;
        return WriteInodeData(idx, content, len);
    }

    /* Ham byte dizisi yaz — içeride \0 byte'ları olabilecek ikili veri
     * (BMP ekran görüntüsü, vb.) için. WriteFile() strlen() kullandığından
     * ilk \0'da keserdi; bu fonksiyon tam olarak verilen uzunluğu yazar. */
    bool WriteFileBytes(int idx, const uint8_t* data, int len) {
        if(idx<0||!nodes[idx].used||nodes[idx].type!=CFS_FILE) return false;
        if(len > CFS_MAX_FILE_SIZE) len = CFS_MAX_FILE_SIZE;
        return WriteInodeData(idx, (const char*)data, len);
    }

    /* Dosyanın içindeki TEK bir byte'ı, tüm içeriği yeniden yazmadan
     * günceller (Hex Editor'ün tek-byte düzenleme özelliği için). Doğru
     * bloğu (offset/CFS_BLOCK_SIZE) ve o bloktaki doğru pozisyonu
     * (offset%CFS_BLOCK_SIZE) bulup doğrudan oraya yazar. */
    bool WriteByteAt(int idx, int offset, uint8_t value){
        if(idx<0||idx>=CFS_MAX_INODES||inode_map_refs[idx]||!nodes[idx].used||nodes[idx].type!=CFS_FILE) return false;
        if(offset<0||offset>=(int)nodes[idx].size) return false;
        uint32_t blk_i = (uint32_t)offset / CFS_BLOCK_SIZE;
        uint32_t blk_off = (uint32_t)offset % CFS_BLOCK_SIZE;
        if(blk_i >= inode_block_count[idx]) return false;
        uint32_t blk = inode_blocks[idx][blk_i];
        if(snap_hold[blk]){                       /* Time Machine: tutulan bloğu yerinde değiştirme -> kopyala */
            int nb=AllocBlock(); if(nb<0) return false;
            for(int i=0;i<CFS_BLOCK_SIZE;i++) block_storage[nb][i]=block_storage[blk][i];
            inode_blocks[idx][blk_i]=(uint32_t)nb; blk=(uint32_t)nb;
        }
        block_storage[blk][blk_off] = value;
        return true;
    }

    int CreateFile(int parent, const char* name) {
        return MkFile(parent, name, "");
    }

    /* Remove a real CandleFS inode and release its allocated data blocks.
     * Directory contents are removed recursively before the directory inode. */
    bool RemoveNode(int idx){
        if(idx<=0||idx>=CFS_MAX_INODES||inode_map_refs[idx]||inode_open_refs[idx]||!nodes[idx].used)return false;
        while(nodes[idx].type==CFS_DIR&&nodes[idx].child_count>0){
            int child=nodes[idx].children[0];
            if(child<0||child>=CFS_MAX_INODES||!nodes[child].used){
                for(int i=0;i<nodes[idx].child_count-1;i++)nodes[idx].children[i]=nodes[idx].children[i+1];
                nodes[idx].children[--nodes[idx].child_count]=-1;
                continue;
            }
            if(!RemoveNode(child))return false;
        }
        int parent=nodes[idx].parent;
        if(parent>=0&&parent<CFS_MAX_INODES&&nodes[parent].used){
            for(int i=0;i<nodes[parent].child_count;i++)if(nodes[parent].children[i]==idx){
                for(int j=i;j<nodes[parent].child_count-1;j++)nodes[parent].children[j]=nodes[parent].children[j+1];
                nodes[parent].children[--nodes[parent].child_count]=-1;
                break;
            }
        }
        FreeInodeBlocks(idx);
        for(int i=0;i<CFS_MAX_CHILDREN;i++)nodes[idx].children[i]=-1;
        nodes[idx].child_count=0;nodes[idx].size=0;nodes[idx].used=false;nodes[idx].parent=-1;
        while(node_count>1&&!nodes[node_count-1].used)node_count--;
        return true;
    }

    /* Move/rename an inode without changing its open or mapped identity. */
    bool RenameNode(int idx,int new_parent,const char* new_name){
        if(idx<=0||idx>=CFS_MAX_INODES||!nodes[idx].used||
           new_parent<0||new_parent>=CFS_MAX_INODES||!nodes[new_parent].used||
           nodes[new_parent].type!=CFS_DIR||!new_name) return false;
        int name_len=0;
        while(new_name[name_len]&&name_len<CFS_NAME_LEN-1) name_len++;
        if(name_len==0||new_name[name_len]!=0||
           (name_len==1&&new_name[0]=='.')||
           (name_len==2&&new_name[0]=='.'&&new_name[1]=='.')) return false;
        if(nodes[idx].type==CFS_DIR){
            int ancestor=new_parent;
            bool reached_root=false;
            for(int depth=0;depth<CFS_MAX_INODES;depth++){
                if(ancestor==idx) return false;
                if(ancestor==0){ reached_root=true; break; }
                ancestor=nodes[ancestor].parent;
                if(ancestor<0||ancestor>=CFS_MAX_INODES||!nodes[ancestor].used) return false;
            }
            if(!reached_root) return false;
        }
        int target=FindChild(new_parent,new_name);
        if(target==idx) return true;
        if(target>=0){
            if(nodes[target].type!=nodes[idx].type ||
               (nodes[target].type==CFS_DIR&&nodes[target].child_count!=0) ||
               inode_map_refs[target] || inode_open_refs[target]) return false;
        }
        int old_parent=nodes[idx].parent;
        if(old_parent<0||old_parent>=CFS_MAX_INODES||!nodes[old_parent].used) return false;
        bool source_linked=false;
        for(int i=0;i<nodes[old_parent].child_count;i++)
            if(nodes[old_parent].children[i]==idx){source_linked=true;break;}
        if(!source_linked) return false;
        if(old_parent!=new_parent && nodes[new_parent].child_count>=CFS_MAX_CHILDREN && target<0)
            return false;
        if(target>=0 && !RemoveNode(target)) return false;
        bool detached=false;
        for(int i=0;i<nodes[old_parent].child_count;i++) if(nodes[old_parent].children[i]==idx){
            for(int j=i;j<nodes[old_parent].child_count-1;j++)
                nodes[old_parent].children[j]=nodes[old_parent].children[j+1];
            nodes[old_parent].children[--nodes[old_parent].child_count]=-1;
            detached=true; break;
        }
        if(!detached) return false;
        VfsNode& destination=nodes[new_parent];
        if(destination.child_count>=CFS_MAX_CHILDREN){
            /* Capacity can only be exceeded when source and destination are
             * the same directory; restore its prior slot on this failure. */
            nodes[old_parent].children[nodes[old_parent].child_count++]=idx;
            return false;
        }
        destination.children[destination.child_count++]=idx;
        nodes[idx].parent=new_parent;
        for(int i=0;i<=name_len;i++) nodes[idx].name[i]=new_name[i];
        return true;
    }

    /* İsme göre child bul */
    int FindChild(int parent, const char* name) {
        if(parent<0) return -1;
        VfsNode& p = nodes[parent];
        for(int i=0;i<p.child_count;i++){
            int ci = p.children[i];
            if(ci<0) continue;
            const char* a=nodes[ci].name; const char* b=name;
            int j=0; while(a[j]&&b[j]&&a[j]==b[j]) j++;
            if(a[j]==b[j]) return ci;
        }
        return -1;
    }

    /* Dosyanın içeriğini döndürür. Eski API bir "const char*" bekliyordu
     * (tek, sürekli bellek bloğu) — CandleFS'te veri ayrık bloklarda
     * olduğu için burada read_buf'a birleştirip null-terminate ediyoruz.
     * NOT: dönen pointer bir sonraki GetData() çağrısına kadar geçerlidir
     * (aynı eski sistemde olduğu gibi tek seferlik/anlık okuma deseni). */
    const char* GetData(int idx) {
        if(idx<0||!nodes[idx].used){ read_buf[0]=0; return (const char*)read_buf; }
        uint32_t sz = nodes[idx].size;
        if(sz > (uint32_t)CFS_MAX_FILE_SIZE) sz = CFS_MAX_FILE_SIZE;
        uint32_t copied=0;
        for(uint32_t i=0;i<inode_block_count[idx] && copied<sz;i++){
            uint32_t blk=inode_blocks[idx][i];
            int chunk = (int)(sz-copied); if(chunk>CFS_BLOCK_SIZE) chunk=CFS_BLOCK_SIZE;
            for(int j=0;j<chunk;j++) read_buf[copied+j]=block_storage[blk][j];
            copied+=(uint32_t)chunk;
        }
        read_buf[copied]=0;
        return (const char*)read_buf;
    }

    bool PinReadOnlyMapping(int idx){
        if(idx<0||idx>=CFS_MAX_INODES||!nodes[idx].used||nodes[idx].type!=CFS_FILE||
           inode_map_refs[idx]==0xFFFFu) return false;
        inode_map_refs[idx]++;
        return true;
    }
    void UnpinReadOnlyMapping(int idx){
        if(idx>=0&&idx<CFS_MAX_INODES&&inode_map_refs[idx]) inode_map_refs[idx]--;
    }
    bool OpenInode(int idx){
        if(idx<0||idx>=CFS_MAX_INODES||!nodes[idx].used||nodes[idx].type!=CFS_FILE||
           inode_open_refs[idx]==0xFFFFu) return false;
        inode_open_refs[idx]++;
        return true;
    }
    void CloseInode(int idx){
        if(idx>=0&&idx<CFS_MAX_INODES&&inode_open_refs[idx]) inode_open_refs[idx]--;
    }
    bool ReadInodeBytes(int idx,uint32_t offset,uint8_t* dst,uint32_t length){
        if(idx<0||idx>=CFS_MAX_INODES||!dst||!nodes[idx].used||nodes[idx].type!=CFS_FILE||
           offset>nodes[idx].size||length>nodes[idx].size-offset) return false;
        uint32_t copied=0;
        while(copied<length){
            uint32_t pos=offset+copied;
            uint32_t block_index=pos/CFS_BLOCK_SIZE;
            uint32_t block_offset=pos%CFS_BLOCK_SIZE;
            if(block_index>=inode_block_count[idx]) return false;
            uint32_t block=inode_blocks[idx][block_index];
            if(block>=CFS_TOTAL_BLOCKS) return false;
            uint32_t chunk=CFS_BLOCK_SIZE-block_offset;
            if(chunk>length-copied) chunk=length-copied;
            for(uint32_t i=0;i<chunk;i++) dst[copied+i]=block_storage[block][block_offset+i];
            copied+=chunk;
        }
        return true;
    }
};

/* Global VFS örneği — shell.cpp'de tanımlanır, extern ile erişilir */
extern VFS g_vfs;

#endif
