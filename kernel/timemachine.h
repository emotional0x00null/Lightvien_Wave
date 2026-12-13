/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef TIMEMACHINE_H
#define TIMEMACHINE_H
/*
 * kernel/timemachine.h — Time Machine (restore points)
 * =====================================================
 * Copy-on-write snapshots of the whole CandleFS. A restore point stores the
 * inode table (names, tree, sizes, block lists) and PINS every data block it
 * references (g_vfs.snap_hold). Pinned blocks are never reused, so a restore
 * point costs only metadata + whatever the live system later overwrites.
 * Slots live on disk after the CandleFS data area (LBA TM_LBA...).
 */
#include "vfs.h"
#include "vfs_persist.h"
#include "clock.h"

#define TM_MAX 8
#define TM_MAGIC 0x544D4331u
#define TM_LBA 24320u
#define TM_SLOT_SECT 128u

struct TmSnap {
    uint32_t magic;
    uint32_t seq;
    uint8_t  autosnap;
    uint32_t files, dirs, bytes;
    uint16_t year; uint8_t month, day, hour, min;
    char     label[40];
    VfsNode  nodes[CFS_MAX_INODES];
    uint32_t iblocks[CFS_MAX_INODES][CFS_DIRECT_BLOCKS];
    uint32_t icount[CFS_MAX_INODES];
};
static_assert(sizeof(TmSnap)<=TM_SLOT_SECT*512,"TmSnap too large for slot");

static TmSnap g_tm[TM_MAX];
static uint32_t g_tm_seq=0;

static bool tm_used(int i){ return i>=0&&i<TM_MAX&&g_tm[i].magic==TM_MAGIC; }
static int  tm_count(){ int n=0; for(int i=0;i<TM_MAX;i++) if(tm_used(i)) n++; return n; }

/* newest first */
static int tm_sorted(int* out){
    int n=0; for(int i=0;i<TM_MAX;i++) if(tm_used(i)) out[n++]=i;
    for(int a=0;a<n;a++) for(int b=a+1;b<n;b++)
        if(g_tm[out[b]].seq>g_tm[out[a]].seq){ int t=out[a]; out[a]=out[b]; out[b]=t; }
    return n;
}

static bool tm_write_slot(int i){
    if(!g_disk.present) return false;
    return g_disk.write(TM_LBA+(uint32_t)i*TM_SLOT_SECT,(sizeof(TmSnap)+511)/512,(const uint8_t*)&g_tm[i]);
}
static void tm_clear_slot_disk(int i){
    uint8_t z[512]; for(int k=0;k<512;k++) z[k]=0;
    if(g_disk.present) g_disk.write_sector(TM_LBA+(uint32_t)i*TM_SLOT_SECT,z);
}

static void tm_hold(const TmSnap& s,int delta){
    for(int n=0;n<CFS_MAX_INODES;n++){
        if(!s.nodes[n].used||s.nodes[n].type!=CFS_FILE) continue;
        for(uint32_t k=0;k<s.icount[n]&&k<(uint32_t)CFS_DIRECT_BLOCKS;k++){
            uint32_t b=s.iblocks[n][k]; if(b>=(uint32_t)CFS_TOTAL_BLOCKS) continue;
            if(delta>0){ if(g_vfs.snap_hold[b]<255) g_vfs.snap_hold[b]++; g_vfs.SetBlockUsed(b,true); }
            else if(g_vfs.snap_hold[b]>0) g_vfs.snap_hold[b]--;
        }
    }
}

/* Call once right after a successful vfs_load(). */
static void tm_load(){
    for(int i=0;i<TM_MAX;i++) g_tm[i].magic=0;
    for(int i=0;i<CFS_TOTAL_BLOCKS;i++) g_vfs.snap_hold[i]=0;
    if(!g_disk.present) return;
    for(int i=0;i<TM_MAX;i++){
        if(!g_disk.read(TM_LBA+(uint32_t)i*TM_SLOT_SECT,(sizeof(TmSnap)+511)/512,(uint8_t*)&g_tm[i])){ g_tm[i].magic=0; continue; }
        if(g_tm[i].magic!=TM_MAGIC){ g_tm[i].magic=0; continue; }
        if(g_tm[i].seq>g_tm_seq) g_tm_seq=g_tm[i].seq;
        tm_hold(g_tm[i],+1);
    }
}

/* Free blocks that are pinned by nobody and used by no live inode. */
static void tm_release_unreferenced(const TmSnap& s){
    static uint8_t live[CFS_TOTAL_BLOCKS];
    for(int b=0;b<CFS_TOTAL_BLOCKS;b++) live[b]=0;
    for(int n=0;n<CFS_MAX_INODES;n++){
        if(!g_vfs.nodes[n].used) continue;
        for(uint32_t k=0;k<g_vfs.inode_block_count[n]&&k<(uint32_t)CFS_DIRECT_BLOCKS;k++){
            uint32_t b=g_vfs.inode_blocks[n][k]; if(b<(uint32_t)CFS_TOTAL_BLOCKS) live[b]=1;
        }
    }
    for(int n=0;n<CFS_MAX_INODES;n++){
        if(!s.nodes[n].used||s.nodes[n].type!=CFS_FILE) continue;
        for(uint32_t k=0;k<s.icount[n]&&k<(uint32_t)CFS_DIRECT_BLOCKS;k++){
            uint32_t b=s.iblocks[n][k];
            if(b<(uint32_t)CFS_TOTAL_BLOCKS&&!g_vfs.snap_hold[b]&&!live[b]) g_vfs.SetBlockUsed(b,false);
        }
    }
}

static bool tm_delete(int i){
    if(!tm_used(i)) return false;
    tm_hold(g_tm[i],-1);
    tm_release_unreferenced(g_tm[i]);
    g_tm[i].magic=0;
    tm_clear_slot_disk(i);
    return vfs_save();
}

static void tm_put(char* d,const char* s,int max){ int i=0; while(s[i]&&i<max-1){d[i]=s[i];i++;} d[i]=0; }

/* Returns slot index or -1. */
static int tm_create(const char* label,bool autosnap){
    if(!g_disk.present) return -1;
    int slot=-1;
    for(int i=0;i<TM_MAX;i++) if(!tm_used(i)){ slot=i; break; }
    if(slot<0){ /* evict the oldest AUTO point */
        uint32_t best=0xFFFFFFFFu;
        for(int i=0;i<TM_MAX;i++) if(g_tm[i].autosnap&&g_tm[i].seq<best){ best=g_tm[i].seq; slot=i; }
        if(slot<0) return -1;
        tm_delete(slot);
    }
    TmSnap& s=g_tm[slot];
    s.magic=TM_MAGIC; s.seq=++g_tm_seq; s.autosnap=autosnap?1:0;
    s.files=0; s.dirs=0; s.bytes=0;
    RtcTime t=rtc_get(); s.year=t.year; s.month=t.month; s.day=t.day; s.hour=t.hour; s.min=t.min;
    tm_put(s.label,label,40);
    for(int n=0;n<CFS_MAX_INODES;n++){
        s.nodes[n]=g_vfs.nodes[n];
        s.icount[n]=g_vfs.inode_block_count[n];
        for(int k=0;k<CFS_DIRECT_BLOCKS;k++) s.iblocks[n][k]=g_vfs.inode_blocks[n][k];
        if(s.nodes[n].used&&n>0){
            if(s.nodes[n].type==CFS_FILE){ s.files++; s.bytes+=s.nodes[n].size; } else s.dirs++;
        }
    }
    tm_hold(s,+1);
    if(!tm_write_slot(slot)||!vfs_save()){ tm_hold(s,-1); s.magic=0; return -1; }
    return slot;
}

/* Whole-system rollback. Caller must restart afterwards (window indices go stale). */
static bool tm_restore_system(int i){
    if(!tm_used(i)) return false;
    TmSnap& s=g_tm[i];
    for(int n=0;n<CFS_MAX_INODES;n++){
        g_vfs.nodes[n]=s.nodes[n];
        g_vfs.inode_block_count[n]=s.icount[n];
        for(int k=0;k<CFS_DIRECT_BLOCKS;k++) g_vfs.inode_blocks[n][k]=s.iblocks[n][k];
        g_vfs.inode_map_refs[n]=0; g_vfs.inode_open_refs[n]=0;
    }
    g_vfs.node_count=1;
    for(int n=0;n<CFS_MAX_INODES;n++) if(g_vfs.nodes[n].used) g_vfs.node_count=n+1;
    for(int w=0;w<CFS_BITMAP_WORDS;w++) g_vfs.block_bitmap[w]=0;
    for(int b=0;b<CFS_TOTAL_BLOCKS;b++) if(g_vfs.snap_hold[b]) g_vfs.SetBlockUsed(b,true);
    return vfs_save();
}

static void tm_unique(int dir,const char* name,char* out){
    tm_put(out,name,32);
    if(g_vfs.FindChild(dir,out)<0) return;
    int base=0; while(name[base]&&base<20) base++;
    for(int k=0;k<1000;k++){
        int p=0; for(;p<base;p++) out[p]=name[p];
        const char* suf=" (restored)"; for(int q=0;suf[q]&&p<31;q++) out[p++]=suf[q];
        if(k>0){ char t[6]; int ti=0,v=k+1; while(v>0){t[ti++]='0'+v%10;v/=10;}
            while(ti>0&&p<31) out[p++]=t[--ti]; }
        out[p]=0;
        if(g_vfs.FindChild(dir,out)<0) return;
    }
}

static int tm_default_dest(const TmSnap& s,int node){
    int p=s.nodes[node].parent;
    if(p>=0&&p<CFS_MAX_INODES&&g_vfs.nodes[p].used&&g_vfs.nodes[p].type==CFS_DIR&&s.nodes[p].used){
        const char* a=g_vfs.nodes[p].name; const char* b=s.nodes[p].name; int k=0;
        while(a[k]&&a[k]==b[k]) k++;
        if(a[k]==0&&b[k]==0) return p;
    }
    int users=g_vfs.FindChild(0,"Users");
    if(users>=0&&g_vfs.nodes[users].child_count>0){
        int u=g_vfs.nodes[users].children[0];
        int d=(u>=0)?g_vfs.FindChild(u,"Desktop"):-1;
        if(d>=0) return d;
    }
    return 0;
}

/* Copies snapshot node (and subtree) into live dir `dest` with FRESH blocks. */
static bool tm_copy_node(const TmSnap& s,int node,int dest,int depth){
    if(depth>12||node<=0||node>=CFS_MAX_INODES||!s.nodes[node].used) return false;
    if(g_vfs.nodes[dest].child_count>=CFS_MAX_CHILDREN) return false;
    char nm[32]; tm_unique(dest,s.nodes[node].name,nm);
    if(s.nodes[node].type==CFS_DIR){
        int d=g_vfs.MkDir(dest,nm); if(d<0) return false;
        for(int c=0;c<s.nodes[node].child_count;c++){
            int ch=s.nodes[node].children[c];
            if(ch>0&&ch<CFS_MAX_INODES&&s.nodes[ch].used&&s.nodes[ch].parent==node) tm_copy_node(s,ch,d,depth+1);
        }
        return true;
    }
    int idx=g_vfs.AllocNode(); if(idx<0) return false;
    uint32_t nb=s.icount[node]; if(nb>(uint32_t)CFS_DIRECT_BLOCKS) return false;
    uint32_t got[CFS_DIRECT_BLOCKS];
    for(uint32_t k=0;k<nb;k++){
        int b=g_vfs.AllocBlock();
        if(b<0){ for(uint32_t j=0;j<k;j++) g_vfs.SetBlockUsed(got[j],false); return false; }
        got[k]=(uint32_t)b;
        uint32_t src=s.iblocks[node][k];
        for(int q=0;q<CFS_BLOCK_SIZE;q++) g_vfs.block_storage[b][q]=g_vfs.block_storage[src][q];
    }
    g_vfs.nodes[idx].Init(nm,CFS_FILE,dest);
    g_vfs.nodes[idx].size=s.nodes[node].size;
    g_vfs.inode_block_count[idx]=nb;
    for(int k=0;k<CFS_DIRECT_BLOCKS;k++) g_vfs.inode_blocks[idx][k]=(uint32_t)k<nb?got[k]:CFS_BLOCK_UNUSED;
    g_vfs.nodes[dest].children[g_vfs.nodes[dest].child_count++]=idx;
    if(idx>=g_vfs.node_count) g_vfs.node_count=idx+1;
    return true;
}

static bool tm_restore_node(int si,int node){
    if(!tm_used(si)) return false;
    int dest=tm_default_dest(g_tm[si],node);
    bool ok=tm_copy_node(g_tm[si],node,dest,0);
    if(ok) vfs_save();
    return ok;
}

/* Provided by shell.cpp: quiet restore point before destructive actions. */
bool TmAutoSnapshot(const char* label);
#endif
