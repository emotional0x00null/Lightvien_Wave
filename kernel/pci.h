/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_PCI_H
#define LIGHTOS_PCI_H
/*
 * kernel/pci.h — Genel amaçlı PCI config-space tarayıcı.
 * ============================================================================
 * USB DESTEĞİNE GİDEN YOLUN İLK, GERÇEK ADIMI — ama kendisi henüz "USB
 * desteği" DEĞİL. Gerçek bir USB yığını şunları gerektirir:
 *   1. [BU DOSYA] PCI'da hangi USB denetleyicisinin (UHCI/OHCI/EHCI/xHCI)
 *      var olduğunu bulmak — denetleyici tipini bilmeden hangi sürücüyü
 *      yazacağımızı bile bilemeyiz.
 *   2. O denetleyiciye özel bir sürücü (xHCI günümüz PC'lerinde en yaygını
 *      ama aynı zamanda en karmaşığı — command ring, event ring, doorbell
 *      register'ları gerektirir; UHCI en basiti ama artık nadir).
 *   3. USB enumeration protokolü (control transfer'lar, device/configuration
 *      descriptor'ları okuma, adres atama).
 *   4. HID sınıf sürücüsü (HID report descriptor'ını ayrıştırıp fare/klavye
 *      paketlerini yorumlamak).
 *
 * Bu dosya SADECE adım 1'i yapar: PCI config space'i (salt okunur, donanım
 * durumunu DEĞİŞTİRMEDEN) tarar ve bulduğu her USB denetleyicisinin
 * vendor:device ID'sini, tipini (prog-if'ten) ve BAR adreslerini serial log'a
 * yazar. Bu, 2-4. adımlardan HANGİSİNİ yazmamız gerektiğini söyler — xHCI mi,
 * yoksa daha basit bir UHCI/OHCI mi var, önce bunu bilmemiz lazım.
 *
 * kernel/net/e1000.h'nin kendi PCI tarama koduyla AYNI, kanıtlanmış 0xCF8/
 * 0xCFC "legacy PCI configuration mechanism #1" tekniğini kullanır — burada
 * genel amaçlı hale getirilip tek bir yere taşındı.
 */
#include <stdint.h>
#include "hal.h"
#include "../drivers/serial.h"

static inline uint32_t pci_cfg_read32(uint8_t bus,uint8_t dev,uint8_t fn,uint8_t reg){
    hal_outl(0xCF8,0x80000000u|((uint32_t)bus<<16)|((uint32_t)dev<<11)|((uint32_t)fn<<8)|(reg&0xFC));
    return hal_inl(0xCFC);
}
static inline void pci_cfg_write32(uint8_t bus,uint8_t dev,uint8_t fn,uint8_t reg,uint32_t v){
    hal_outl(0xCF8,0x80000000u|((uint32_t)bus<<16)|((uint32_t)dev<<11)|((uint32_t)fn<<8)|(reg&0xFC));
    hal_outl(0xCFC,v);
}

enum UsbControllerType { USB_CTRL_UHCI=0, USB_CTRL_OHCI=1, USB_CTRL_EHCI=2, USB_CTRL_XHCI=3, USB_CTRL_UNKNOWN=4 };

struct PciUsbController {
    uint8_t  bus,dev,fn;
    uint16_t vendor_id,device_id;
    uint8_t  prog_if;
    UsbControllerType type;
    uint32_t bar0; /* UHCI: I/O BAR; OHCI/EHCI/xHCI: MMIO BAR (BAR0, 32-bit alt kısım) */
};

static const char* UsbControllerTypeName(UsbControllerType t){
    switch(t){
        case USB_CTRL_UHCI: return "UHCI (USB 1.1)";
        case USB_CTRL_OHCI: return "OHCI (USB 1.1)";
        case USB_CTRL_EHCI: return "EHCI (USB 2.0)";
        case USB_CTRL_XHCI: return "xHCI (USB 3.x)";
        default: return "bilinmeyen tip";
    }
}

/* Tüm PCI bus/device/function uzayını tarar (fonksiyon 0 yanıt vermeyen
 * slotları atlar; yanıt verirse, çok fonksiyonlu olabileceği için 1-7'yi de
 * dener — header type'ın bit7'sine bakmak yerine basitçe hepsini deniyoruz,
 * yanıt vermeyenler zaten 0xFFFFFFFF döner ve atlanır). Bulunan her USB
 * denetleyicisini out[] dizisine yazar, bulunan sayıyı döner. Salt okunur —
 * hiçbir PCI/donanım durumunu DEĞİŞTİRMEZ. */
static int pci_scan_usb_controllers(PciUsbController* out,int max_out){
    int count=0;
    for(uint32_t bus=0;bus<256 && count<max_out;bus++){
        for(uint8_t dev=0;dev<32 && count<max_out;dev++){
            for(uint8_t fn=0;fn<8 && count<max_out;fn++){
                uint32_t id=pci_cfg_read32((uint8_t)bus,dev,fn,0x00);
                if(id==0xFFFFFFFFu) { if(fn==0) break; else continue; } /* slot boş */

                uint32_t classreg=pci_cfg_read32((uint8_t)bus,dev,fn,0x08);
                uint8_t class_code = (uint8_t)(classreg>>24);
                uint8_t subclass   = (uint8_t)(classreg>>16);
                uint8_t prog_if    = (uint8_t)(classreg>>8);

                /* 0x0C = Serial Bus Controller, 0x03 = USB */
                if(class_code==0x0C && subclass==0x03){
                    PciUsbController& c=out[count++];
                    c.bus=(uint8_t)bus; c.dev=dev; c.fn=fn;
                    c.vendor_id=(uint16_t)(id&0xFFFF);
                    c.device_id=(uint16_t)(id>>16);
                    c.prog_if=prog_if;
                    /* prog-if: 0x00=UHCI, 0x10=OHCI, 0x20=EHCI, 0x30=xHCI (standart PCI sınıf kodu ataması) */
                    switch(prog_if){
                        case 0x00: c.type=USB_CTRL_UHCI; break;
                        case 0x10: c.type=USB_CTRL_OHCI; break;
                        case 0x20: c.type=USB_CTRL_EHCI; break;
                        case 0x30: c.type=USB_CTRL_XHCI; break;
                        default:   c.type=USB_CTRL_UNKNOWN; break;
                    }
                    c.bar0=pci_cfg_read32((uint8_t)bus,dev,fn,0x10);
                }
            }
        }
    }
    return count;
}

/* Taramayı çalıştırıp sonucu serial log'a yazar. start_shell()'in başında,
 * diğer donanım tespitleriyle (ring3 proof, scheduler proof) aynı yerde
 * çağrılabilir — GUI/kullanıcı akışını hiç etkilemez. */
static void run_pci_usb_scan(){
    static const int MAX_USB_CTRL = 8;
    static PciUsbController found[MAX_USB_CTRL];
    int n=pci_scan_usb_controllers(found,MAX_USB_CTRL);
    if(n==0){
        serial_log("pci: hic USB denetleyicisi bulunamadi (PCI'da 0x0C/0x03 sinifinda cihaz yok)");
        return;
    }
    serial_puts(COM1,"pci: "); serial_hex(COM1,(uint32_t)n); serial_puts(COM1," USB denetleyicisi bulundu:\n");
    for(int i=0;i<n;i++){
        PciUsbController& c=found[i];
        serial_puts(COM1,"  bus="); serial_hex(COM1,c.bus);
        serial_puts(COM1," dev="); serial_hex(COM1,c.dev);
        serial_puts(COM1," fn="); serial_hex(COM1,c.fn);
        serial_puts(COM1," vendor="); serial_hex(COM1,c.vendor_id);
        serial_puts(COM1," device="); serial_hex(COM1,c.device_id);
        serial_puts(COM1," tip="); serial_puts(COM1,UsbControllerTypeName(c.type));
        serial_puts(COM1," bar0="); serial_hex(COM1,c.bar0);
        serial_puts(COM1,"\n");
    }
}

#endif
