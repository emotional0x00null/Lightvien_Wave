/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef LIGHTVIEN_ATAPI_H
#define LIGHTVIEN_ATAPI_H
/*
 * drivers/atapi.h — ATAPI CD/DVD-ROM driver (PIO, packet commands)
 * Probes the four legacy IDE positions (primary/secondary x master/slave), so a disc
 * attached by QEMU (-cdrom / media=cdrom), VirtualBox, VMware or real IDE hardware is found.
 * Media is polled with TEST UNIT READY; READ CAPACITY gives the size, READ(10) reads 2048-byte sectors.
 */
#include <stdint.h>
#include "ata.h"


struct AtapiDrive {
    bool     present;        /* an ATAPI device answered */
    bool     media;          /* a disc is loaded and readable */
    uint16_t base; uint8_t drive;
    uint32_t sectors;        /* 2048-byte sectors on the disc */
    uint32_t media_gen;      /* increments each time a (new) disc appears */
    char     model[41];

    bool wait_ready(int spins=2000000){
        for(int i=0;i<spins;i++){
            uint8_t s=ata_inb(ATA_STATUS(base));
            if(!(s&ATA_SR_BSY)) return true;
        }
        return false;
    }
    /* Send a 12-byte packet; read up to `cap` bytes of reply into buf. Returns bytes read or -1. */
    int packet(const uint8_t* cdb,uint8_t* buf,uint32_t cap){
        ata_outb(ATA_DRIVE(base),0xA0|(drive<<4)); ata_delay(base);
        if(!wait_ready()) return -1;
        ata_outb(ATA_CTRL(base),0x02);                       /* nIEN: polled operation */
        ata_outb(ATA_ERR(base),0);                           /* features: PIO */
        ata_outb(ATA_LBA_MID(base),(uint8_t)(cap>0xFFFE?0xFE:cap&0xFF));
        ata_outb(ATA_LBA_HI(base),(uint8_t)((cap>0xFFFE?0xFFFE:cap)>>8));
        ata_outb(ATA_CMD(base),0xA0);                        /* PACKET */
        ata_delay(base);
        for(int i=0;i<2000000;i++){
            uint8_t s=ata_inb(ATA_STATUS(base));
            if(s&ATA_SR_ERR) return -1;
            if(!(s&ATA_SR_BSY)&&(s&ATA_SR_DRQ)) break;
            if(i==1999999) return -1;
        }
        for(int i=0;i<6;i++) ata_outw(ATA_DATA(base),(uint16_t)(cdb[i*2]|(cdb[i*2+1]<<8)));
        uint32_t got=0;
        for(;;){
            for(int i=0;i<4000000;i++){
                uint8_t s=ata_inb(ATA_STATUS(base));
                if(!(s&ATA_SR_BSY)) break;
                if(i==3999999) return -1;
            }
            uint8_t s=ata_inb(ATA_STATUS(base));
            if(s&ATA_SR_ERR) return -1;
            if(!(s&ATA_SR_DRQ)) break;                       /* command complete */
            uint32_t n=(uint32_t)ata_inb(ATA_LBA_MID(base))|((uint32_t)ata_inb(ATA_LBA_HI(base))<<8);
            for(uint32_t k=0;k<n;k+=2){
                uint16_t w=ata_inw(ATA_DATA(base));
                if(buf&&got+1<cap){ buf[got]=(uint8_t)w; buf[got+1]=(uint8_t)(w>>8); }
                got+=2;
            }
        }
        return (int)got;
    }
    bool unit_ready(){ uint8_t cdb[12]={0}; return packet(cdb,0,0)>=0; }
    bool read_capacity(){
        uint8_t cdb[12]={0x25}; uint8_t r[8]={0};
        if(packet(cdb,r,8)<8) return false;
        uint32_t last=((uint32_t)r[0]<<24)|((uint32_t)r[1]<<16)|((uint32_t)r[2]<<8)|r[3];
        uint32_t bs=((uint32_t)r[4]<<24)|((uint32_t)r[5]<<16)|((uint32_t)r[6]<<8)|r[7];
        if(bs!=2048) return false;
        sectors=last+1; return true;
    }
    bool probe_at(uint16_t b,uint8_t d){
        base=b; drive=d; present=false; media=false;
        ata_outb(ATA_DRIVE(base),0xA0|(drive<<4)); ata_delay(base);
        if(ata_inb(ATA_STATUS(base))==0xFF) return false;    /* floating bus */
        /* Never SRST here: it would reset the boot disk sharing this channel.
           IDENTIFY DEVICE (0xEC) makes an ATAPI device abort and present its 0x14/0xEB signature. */
        ata_outb(ATA_CTRL(base),0x02);
        ata_outb(ATA_CMD(base),0xEC); ata_delay(base);
        wait_ready(4000000);
        uint8_t st=ata_inb(ATA_STATUS(base));
        if(st==0) return false;                              /* no device */
        if(st&ATA_SR_DRQ){ for(int i=0;i<256;i++) (void)ata_inw(ATA_DATA(base)); return false; }   /* plain ATA disk: drain */
        if(ata_inb(ATA_LBA_MID(base))!=0x14 || ata_inb(ATA_LBA_HI(base))!=0xEB) return false;   /* ATAPI signature */
        ata_outb(ATA_CMD(base),0xA1);                        /* IDENTIFY PACKET DEVICE */
        ata_delay(base);
        if(!wait_ready()) return false;
        if(!ata_wait_drq(base)) return false;
        uint16_t id[256]; for(int i=0;i<256;i++) id[i]=ata_inw(ATA_DATA(base));
        if(((id[0]>>8)&0x1F)!=5) return false;               /* device type 5 = CD/DVD */
        int mi=0; for(int w=27;w<=46;w++){ model[mi++]=(char)(id[w]>>8); model[mi++]=(char)(id[w]&0xFF); }
        model[40]=0; for(int i=39;i>=0&&model[i]==' ';i--) model[i]=0;
        present=true; return true;
    }
    bool init(){
        media=false; present=false; sectors=0; model[0]=0;
        static const uint16_t bases[2]={0x1F0,0x170};
        for(int b=0;b<2;b++) for(int d=0;d<2;d++) if(probe_at(bases[b],(uint8_t)d)) { poll(true); return true; }
        return false;
    }
    /* Re-check the tray; returns true when media state changed. Cheap enough to call about once a second. */
    bool poll(bool force=false){
        if(!present) return false;
        bool had=media; bool now=false;
        for(int t=0;t<3&&!now;t++){ if(unit_ready()) now=read_capacity(); else { uint8_t cdb[12]={0x03}; uint8_t sense[18]; packet(cdb,sense,18); } }
        media=now;
        if(now&&!had) media_gen++;
        if(!now) sectors=0;
        return now!=had;
    }
    /* Read `count` 2048-byte sectors starting at lba. */
    bool read(uint32_t lba,uint32_t count,uint8_t* buf){
        if(!media||lba>=sectors||count==0||count>32||lba+count>sectors) return false;
        uint8_t cdb[12]={0x28,0,(uint8_t)(lba>>24),(uint8_t)(lba>>16),(uint8_t)(lba>>8),(uint8_t)lba,0,(uint8_t)(count>>8),(uint8_t)count,0,0,0};
        int n=packet(cdb,buf,count*2048);
        return n>=(int)(count*2048);
    }
};
inline AtapiDrive g_cd;
#endif
