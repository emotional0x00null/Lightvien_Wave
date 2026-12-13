/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_PCI_NET_H
#define LIGHTOS_PCI_NET_H
/*
 * kernel/pci_net.h — find and identify network adapters on the PCI bus
 * ============================================================================
 * WHY: "the system cannot find Wi-Fi" has two very different causes:
 *   (a) the adapter is not even visible on the bus (it is USB, or disabled), or
 *   (b) the adapter IS there but Lightvien has no driver for that chip.
 * Lightvien only ships two Ethernet drivers (RTL8139, a few old Intel e1000 parts)
 * and NO Wi-Fi driver, so on real hardware the answer is almost always (b).
 * This file makes that visible: it enumerates every PCI function, classifies the
 * network ones, names the chip when it is in a small built-in table, and says
 * whether Lightvien has a driver. Results are shown in the tray's network panel and
 * by the Terminal commands `lspci` and `net`.
 *
 * Scope: PCI / PCIe only. A USB Wi-Fi dongle is invisible here; USB needs the xHCI
 * driver (kernel/usb/xhci.h).
 */
#include <stdint.h>
#include "pci.h"

struct PciDev { uint8_t bus,dev,fn; uint16_t vendor,device; uint8_t cls,sub,prog; };
static const int PCI_MAX_DEVS=96;
static PciDev g_pci_devs[PCI_MAX_DEVS];
static int    g_pci_ndev=-1;                         /* -1 = not enumerated yet */

static void pci_enum_all(){
    g_pci_ndev=0;
    for(int bus=0;bus<256 && g_pci_ndev<PCI_MAX_DEVS;bus++){
        for(int dev=0;dev<32 && g_pci_ndev<PCI_MAX_DEVS;dev++){
            uint32_t id0=pci_cfg_read32((uint8_t)bus,(uint8_t)dev,0,0);
            if((id0&0xFFFF)==0xFFFF) continue;
            uint32_t hdr=(pci_cfg_read32((uint8_t)bus,(uint8_t)dev,0,0x0C)>>16)&0xFF;
            int nfn=(hdr&0x80)?8:1;                   /* multi-function device? */
            for(int fn=0;fn<nfn && g_pci_ndev<PCI_MAX_DEVS;fn++){
                uint32_t id=pci_cfg_read32((uint8_t)bus,(uint8_t)dev,(uint8_t)fn,0);
                if((id&0xFFFF)==0xFFFF) continue;
                uint32_t cc=pci_cfg_read32((uint8_t)bus,(uint8_t)dev,(uint8_t)fn,8);
                PciDev& d=g_pci_devs[g_pci_ndev++];
                d.bus=(uint8_t)bus; d.dev=(uint8_t)dev; d.fn=(uint8_t)fn;
                d.vendor=(uint16_t)(id&0xFFFF); d.device=(uint16_t)(id>>16);
                d.cls=(uint8_t)(cc>>24); d.sub=(uint8_t)(cc>>16); d.prog=(uint8_t)(cc>>8);
            }
        }
    }
}

/* ── names ─────────────────────────────────────────────────────────────── */
static const char* pci_vendor_name(uint16_t v){
    switch(v){
        case 0x8086: return "Intel";       case 0x10EC: return "Realtek";
        case 0x168C: return "Qualcomm Atheros"; case 0x17CB: return "Qualcomm";
        case 0x14E4: return "Broadcom";    case 0x14C3: return "MediaTek";
        case 0x1814: return "Ralink";      case 0x1022: return "AMD";
        case 0x10DE: return "NVIDIA";      case 0x1B21: return "ASMedia";
        case 0x1234: return "QEMU";        case 0x1AF4: return "Red Hat virtio";
        case 0x80EE: return "VirtualBox";  case 0x15AD: return "VMware";
        case 0x1969: return "Atheros";     case 0x11AB: return "Marvell";
    }
    return "";
}
struct PciChip { uint16_t v,d; const char* name; };
static const PciChip PCI_CHIPS[]={
    /* Intel Wi-Fi (iwlwifi family) */
    {0x8086,0x2723,"Wi-Fi 6 AX200"},   {0x8086,0x2725,"Wi-Fi 6E AX210"},  {0x8086,0x06F0,"Wi-Fi 6 AX201"},
    {0x8086,0xA0F0,"Wi-Fi 6 AX201"},   {0x8086,0x43F0,"Wi-Fi 6 AX201"},   {0x8086,0x34F0,"Wi-Fi 6 AX201"},
    {0x8086,0x02F0,"Wi-Fi 6 AX201"},   {0x8086,0x51F0,"Wi-Fi 6E AX211"},  {0x8086,0x51F1,"Wi-Fi 6E AX211"},
    {0x8086,0x54F0,"Wi-Fi 6E AX211"},  {0x8086,0x7AF0,"Wi-Fi 6E AX211"},  {0x8086,0x7E40,"Wi-Fi 6E AX211"},
    {0x8086,0x2526,"Wireless-AC 9260"},{0x8086,0x9DF0,"Wireless-AC 9560"},{0x8086,0xA370,"Wireless-AC 9560"},
    {0x8086,0x24FD,"Wireless-AC 8265"},{0x8086,0x24F3,"Wireless-AC 8260"},{0x8086,0x24FB,"Wireless-AC 3168"},
    {0x8086,0x095A,"Wireless 7265"},   {0x8086,0x095B,"Wireless 7265"},   {0x8086,0x08B1,"Wireless 7260"},
    {0x8086,0x08B2,"Wireless 7260"},   {0x8086,0x08B3,"Wireless 3160"},   {0x8086,0x3165,"Wireless-AC 3165"},
    /* Realtek Wi-Fi */
    {0x10EC,0xC821,"RTL8821CE"}, {0x10EC,0xC822,"RTL8822CE"}, {0x10EC,0xB822,"RTL8822BE"}, {0x10EC,0x8821,"RTL8821AE"},
    {0x10EC,0x8723,"RTL8723BE"}, {0x10EC,0x8179,"RTL8188EE"}, {0x10EC,0x818B,"RTL8192EE"}, {0x10EC,0x885A,"RTL8852AE"},
    {0x10EC,0xB852,"RTL8852BE"}, {0x10EC,0xC852,"RTL8852CE"}, {0x10EC,0xB85B,"RTL8852BE"}, {0x10EC,0x8852,"RTL8852AE"},
    /* Realtek Ethernet */
    {0x10EC,0x8168,"RTL8111/8168 Gigabit"}, {0x10EC,0x8136,"RTL810x Fast Ethernet"}, {0x10EC,0x8139,"RTL8139"},
    {0x10EC,0x8125,"RTL8125 2.5GbE"},       {0x10EC,0x2502,"RTL8125 2.5GbE"},        {0x10EC,0x8161,"RTL8111 Gigabit"},
    /* Intel Ethernet */
    {0x8086,0x15BE,"I219-V"}, {0x8086,0x15B8,"I219-V"}, {0x8086,0x15BB,"I219-LM"}, {0x8086,0x0D4F,"I219-V"},
    {0x8086,0x1A1E,"I219-LM"},{0x8086,0x15F3,"I225-V 2.5GbE"}, {0x8086,0x125C,"I226-V 2.5GbE"},
    {0x8086,0x1533,"I210 Gigabit"}, {0x8086,0x1539,"I211 Gigabit"}, {0x8086,0x153A,"I217-LM"}, {0x8086,0x153B,"I217-V"},
    {0x8086,0x10D3,"82574L Gigabit"}, {0x8086,0x100E,"82540EM (e1000)"}, {0x8086,0x1004,"82543GC (e1000)"},
    /* Qualcomm / Atheros Wi-Fi */
    {0x168C,0x003E,"QCA6174"}, {0x168C,0x0042,"QCA9377"}, {0x168C,0x0032,"AR9485"}, {0x168C,0x0030,"AR93xx"},
    {0x168C,0x0034,"AR9462"},  {0x168C,0x002A,"AR928X"},  {0x168C,0x002B,"AR9285"}, {0x168C,0x0036,"AR9565"},
    {0x17CB,0x1103,"WCN6855 Wi-Fi 6E"}, {0x17CB,0x1101,"QCA6390"}, {0x17CB,0x1104,"QCNFA765"},
    /* Broadcom Wi-Fi */
    {0x14E4,0x43A0,"BCM4360"}, {0x14E4,0x43B1,"BCM4352"}, {0x14E4,0x4353,"BCM43224"}, {0x14E4,0x4727,"BCM4313"},
    {0x14E4,0x43A3,"BCM4350"}, {0x14E4,0x4331,"BCM4331"},
    /* MediaTek Wi-Fi */
    {0x14C3,0x7961,"MT7921 Wi-Fi 6"}, {0x14C3,0x7922,"MT7922 Wi-Fi 6E"}, {0x14C3,0x0608,"MT7608"},
    {0x14C3,0x7662,"MT7662E"}, {0x14C3,0x7630,"MT7630E"}, {0x14C3,0x7610,"MT7610E"}, {0x14C3,0x7902,"MT7902"},
    {0x1814,0x3290,"RT3290"},  {0x1814,0x3090,"RT3090"},
    /* virtual NICs */
    {0x1AF4,0x1000,"virtio-net"}, {0x1022,0x2000,"PCnet (AMD)"}, {0x15AD,0x07B0,"VMXNET3"}, {0x15AD,0x0720,"VMXNET"},
};
static void pci_cat(char* d,const char* s){ int n=0; while(d[n]) n++; while(*s&&n<46) d[n++]=*s++; d[n]=0; }
static void pci_hex16(char* d,uint16_t v){ static const char* h="0123456789ABCDEF"; int n=0; while(d[n]) n++;
    d[n++]=h[(v>>12)&15]; d[n++]=h[(v>>8)&15]; d[n++]=h[(v>>4)&15]; d[n++]=h[v&15]; d[n]=0; }

/* "Intel Wi-Fi 6 AX201" or, if unknown, "Intel [06F0]" / "[8086:06F0]". */
static void pci_chip_name(const PciDev& dv,char* out){
    out[0]=0;
    const char* vn=pci_vendor_name(dv.vendor);
    if(vn[0]){ pci_cat(out,vn); pci_cat(out," "); }
    for(unsigned i=0;i<sizeof(PCI_CHIPS)/sizeof(PCI_CHIPS[0]);i++)
        if(PCI_CHIPS[i].v==dv.vendor && PCI_CHIPS[i].d==dv.device){ pci_cat(out,PCI_CHIPS[i].name); return; }
    if(vn[0]){ pci_cat(out,"["); pci_hex16(out,dv.device); pci_cat(out,"]"); }
    else     { pci_cat(out,"["); pci_hex16(out,dv.vendor); pci_cat(out,":"); pci_hex16(out,dv.device); pci_cat(out,"]"); }
}

/* Does Lightvien have a driver for this exact chip? Mirrors rtl8139.h / e1000.h. */
static const char* pci_driver_for(const PciDev& d){
    if(d.vendor==0x10EC && d.device==0x8139) return "rtl8139";
    if(d.vendor==0x8086 && (d.device==0x1004||d.device==0x100E||d.device==0x1015||d.device==0x1026||d.device==0x107C)) return "e1000";
    return 0;
}

enum { PK_NONE=0, PK_ETH, PK_WIFI, PK_BT };
static int pci_net_kind(const PciDev& d){
    if(d.cls==0x02){ if(d.sub==0x00) return PK_ETH; if(d.sub==0x80) return PK_WIFI; return PK_NONE; }  /* 0x0280 = "other network" = Wi-Fi on laptops */
    if(d.cls==0x0D){ if(d.sub==0x11) return PK_BT; if(d.sub==0x20||d.sub==0x21||d.sub==0x40||d.sub==0x80) return PK_WIFI; }
    return PK_NONE;
}

/* ── summary for the UI ────────────────────────────────────────────────── */
struct NetProbe {
    bool probed;
    int  n_eth, n_wifi, n_bt;
    bool eth_driver, wifi_driver;          /* Lightvien can drive the first one found */
    char eth_name[48], wifi_name[48];
    uint16_t eth_v,eth_d,wifi_v,wifi_d;
};
static NetProbe g_netprobe;

static void pci_net_probe(){
    if(g_pci_ndev<0) pci_enum_all();
    NetProbe& p=g_netprobe; p.n_eth=p.n_wifi=p.n_bt=0; p.eth_name[0]=p.wifi_name[0]=0; p.eth_driver=p.wifi_driver=false;
    for(int i=0;i<g_pci_ndev;i++){
        const PciDev& d=g_pci_devs[i]; int k=pci_net_kind(d);
        if(k==PK_ETH){ if(!p.n_eth){ pci_chip_name(d,p.eth_name); p.eth_v=d.vendor; p.eth_d=d.device; p.eth_driver=pci_driver_for(d)!=0; } p.n_eth++; }
        else if(k==PK_WIFI){ if(!p.n_wifi){ pci_chip_name(d,p.wifi_name); p.wifi_v=d.vendor; p.wifi_d=d.device; p.wifi_driver=false; } p.n_wifi++; }
        else if(k==PK_BT) p.n_bt++;
    }
    p.probed=true;
    serial_puts(COM1,"net: PCI ethernet adapters="); serial_hex(COM1,(uint32_t)p.n_eth);
    serial_puts(COM1,p.eth_name[0]?" first=":""); serial_puts(COM1,p.eth_name);
    serial_puts(COM1,p.n_eth?(p.eth_driver?" (driver available)\n":" (NO driver)\n"):"\n");
    serial_puts(COM1,"net: PCI wi-fi adapters="); serial_hex(COM1,(uint32_t)p.n_wifi);
    serial_puts(COM1,p.wifi_name[0]?" first=":""); serial_puts(COM1,p.wifi_name); serial_puts(COM1," (no Wi-Fi driver in LightOS)\n");
}

/* ── Terminal backends ─────────────────────────────────────────────────── */
static const char* pci_class_name(const PciDev& d){
    switch(d.cls){
        case 0x01: return d.sub==0x06?"SATA":(d.sub==0x08?"NVMe":"Storage");
        case 0x02: return d.sub==0x00?"Ethernet":(d.sub==0x80?"Network (Wi-Fi?)":"Network");
        case 0x03: return "Display";   case 0x04: return d.sub==0x03?"Audio":"Multimedia";
        case 0x06: return "Bridge";    case 0x07: return "Comm";   case 0x08: return "System";
        case 0x0C: return d.sub==0x03?(d.prog==0x30?"USB xHCI":(d.prog==0x20?"USB EHCI":(d.prog==0x10?"USB OHCI":(d.prog==0x00?"USB UHCI":"USB")))):"Serial bus";
        case 0x0D: return d.sub==0x11?"Bluetooth":"Wireless";
        case 0x00: return "Unclassified"; case 0x05: return "Memory"; case 0x0B: return "Processor";
    }
    return "Other";
}
static void pci_hex8(char* d,uint8_t v){ static const char* h="0123456789abcdef"; int n=0; while(d[n]) n++; d[n++]=h[v>>4]; d[n++]=h[v&15]; d[n]=0; }

/* Terminal `lspci`: fills one line per call (index 0..n-1), returns 0 when finished. */
extern "C" int lspci_line(int idx,char* out,int cap){
    if(g_pci_ndev<0) pci_enum_all();
    if(idx>=g_pci_ndev) return 0;
    const PciDev& d=g_pci_devs[idx]; char b[64]; b[0]=0;
    pci_hex8(b,d.bus); pci_cat(b,":"); pci_hex8(b,d.dev); pci_cat(b,"."); { char t[2]={(char)('0'+d.fn),0}; pci_cat(b,t); }
    pci_cat(b," "); pci_hex16(b,d.vendor); pci_cat(b,":"); pci_hex16(b,d.device); pci_cat(b," ");
    pci_cat(b,pci_class_name(d)); pci_cat(b," ");
    const char* vn=pci_vendor_name(d.vendor); if(vn[0]) pci_cat(b,vn);
    int n=0; while(b[n]&&n<cap-1){ out[n]=b[n]; n++; } out[n]=0; return 1;
}
/* Terminal `net`: one summary line per call, 0 when finished. */
extern "C" int net_summary_line(int idx,char* out,int cap){
    if(!g_netprobe.probed) pci_net_probe();
    const NetProbe& p=g_netprobe; char b[96]; b[0]=0;
    if(idx==0){ pci_cat(b,"Ethernet adapters: "); char t[4]={(char)('0'+p.n_eth%10),0}; pci_cat(b,t); if(p.eth_name[0]){ pci_cat(b,"  "); pci_cat(b,p.eth_name); } }
    else if(idx==1){ pci_cat(b,p.n_eth?(p.eth_driver?"  driver: yes (RTL8139 / e1000)":"  driver: NO (only RTL8139 / old e1000 supported)"):"  (none on PCI)"); }
    else if(idx==2){ pci_cat(b,"Wi-Fi adapters:     "); char t[4]={(char)('0'+p.n_wifi%10),0}; pci_cat(b,t); if(p.wifi_name[0]){ pci_cat(b,"  "); pci_cat(b,p.wifi_name); } }
    else if(idx==3){ pci_cat(b,p.n_wifi?"  driver: NO (Lightvien has no Wi-Fi driver)":"  none on PCI (a USB dongle needs the USB driver)"); }
    else if(idx==4){ pci_cat(b,"Bluetooth (PCI):    "); char t[4]={(char)('0'+p.n_bt%10),0}; pci_cat(b,t); }
    else return 0;
    int n=0; while(b[n]&&n<cap-1){ out[n]=b[n]; n++; } out[n]=0; return 1;
}

#endif
