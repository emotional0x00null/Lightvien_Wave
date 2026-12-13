/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_POWER_H
#define LIGHTOS_POWER_H
/*
 * kernel/power.h — battery / AC power status for the taskbar tray
 * ============================================================================
 * WHAT IS REAL
 *   power_probe() walks the ACPI tables (RSDP -> XSDT/RSDT -> FADT, DSDT, SSDTs):
 *     - FADT "Preferred PM Profile": laptop/tablet vs. desktop,
 *     - a Control Method Battery device (_HID "PNP0C0A") in the AML byte stream,
 *     - an AC adapter device ("ACPI0003").
 *   So LightOS genuinely knows whether the machine HAS a battery.
 *
 * WHAT IS NOT (YET) REAL
 *   The charge percentage and the charging state live behind ACPI control methods
 *   (_BST/_BIF), which are AML code that usually reads the laptop's embedded
 *   controller. Evaluating them needs an AML interpreter (e.g. uACPI/ACPICA), which
 *   LightOS does not have yet. Until then level_known stays false on real hardware
 *   and the tray shows "--%" instead of inventing a number.
 *
 * SIMULATION (for UI work and demos): the Terminal command
 *       battery 73 charging      battery 20      battery off      battery
 *   feeds a fake level through the very same path a real reader would use, and the
 *   tray labels it "(simulated)". A future AML-based reader only has to fill
 *   g_power.level_known / percent / charging / ac_online / minutes.
 */
#include <stdint.h>
#include "acpi.h"
#include "../drivers/serial.h"

struct PowerInfo {
    bool probed;
    bool battery_hw;      /* ACPI control-method battery device present */
    bool ac_hw;           /* ACPI AC adapter device present */
    bool mobile;          /* FADT PM profile says laptop / tablet */
    bool level_known;     /* percent/charging below are valid */
    bool charging;
    bool ac_online;
    bool simulated;
    int  percent;         /* 0..100, valid if level_known */
    int  minutes;         /* estimated minutes left/to full, -1 unknown */
    uint8_t pm_profile;
};
static PowerInfo g_power;

static bool pw_contains(uint64_t addr,uint32_t len,const char* pat){
    int pl=0; while(pat[pl]) pl++;
    if(len<(uint32_t)pl) return false;
    for(uint32_t i=0;i+pl<=len;i++){
        if(mem8(addr+i)!=(uint8_t)pat[0]) continue;
        int k=1; while(k<pl && mem8(addr+i+k)==(uint8_t)pat[k]) k++;
        if(k==pl) return true;
    }
    return false;
}
static void pw_scan_table(uint64_t tbl){
    uint32_t len=mem32(tbl+4);
    if(len<36 || len>(8u<<20)) return;                 /* sanity: tables are < 8 MiB */
    if(pw_contains(tbl+36,len-36,"PNP0C0A")) g_power.battery_hw=true;
    if(pw_contains(tbl+36,len-36,"ACPI0003")) g_power.ac_hw=true;
}

static void power_probe(){
    g_power.probed=true; g_power.percent=-1; g_power.minutes=-1;
    uint64_t rsdp=acpi_find_rsdp();
    if(!rsdp) return;
    uint8_t rev=mem8(rsdp+15);
    uint64_t xsdt=(rev>=2)?mem64(rsdp+24):0, rsdt=mem32(rsdp+16);
    uint64_t table=0; uint32_t esz=4, tlen=0;
    if(xsdt && acpi_sig(xsdt,"XSDT") && acpi_checksum_ok(xsdt,mem32(xsdt+4))){ table=xsdt; esz=8; tlen=mem32(xsdt+4); }
    else if(rsdt && acpi_sig(rsdt,"RSDT") && acpi_checksum_ok(rsdt,mem32(rsdt+4))){ table=rsdt; esz=4; tlen=mem32(rsdt+4); }
    else return;
    if(tlen<36) return;
    uint32_t n=(tlen-36)/esz; if(n>64) n=64;
    for(uint32_t i=0;i<n;i++){
        uint64_t t=(esz==8)?mem64(table+36+i*8):(uint64_t)mem32(table+36+i*4);
        if(!t) continue;
        if(acpi_sig(t,"FACP")){
            g_power.pm_profile=mem8(t+45);               /* Preferred_PM_Profile */
            g_power.mobile=(g_power.pm_profile==2||g_power.pm_profile==8);
            uint8_t frev=mem8(t+8);
            uint64_t dsdt=(frev>=2 && mem32(t+4)>148)?mem64(t+140):0;
            if(!dsdt) dsdt=mem32(t+40);
            if(dsdt && acpi_sig(dsdt,"DSDT")) pw_scan_table(dsdt);
        } else if(acpi_sig(t,"SSDT")){
            pw_scan_table(t);
        }
    }
    serial_puts(COM1,g_power.battery_hw ? "power: ACPI battery device found (charge level not readable: no AML interpreter)\n"
                                        : "power: no ACPI battery device (desktop / VM / AC only)\n");
}

static void power_sim(int pct,bool charging){
    if(pct<0) pct=0; if(pct>100) pct=100;
    g_power.simulated=true; g_power.battery_hw=true; g_power.level_known=true;
    g_power.percent=pct; g_power.charging=charging; g_power.ac_online=charging;
    g_power.minutes=charging?(100-pct)*90/100*60/60:(pct*3);   /* rough demo estimate */
}
static void power_sim_off(){
    g_power.simulated=false; g_power.level_known=false; g_power.charging=false;
    g_power.ac_online=false; g_power.percent=-1; g_power.minutes=-1;
    g_power.probed=false; power_probe();                          /* back to what the hardware says */
}

/* Terminal command backend: "battery", "battery 73", "battery 73 charging", "battery off". */
extern "C" int power_cli(const char* arg,char* out,int cap){
    int n=0; auto put=[&](const char* s){ while(*s && n<cap-1) out[n++]=*s++; out[n]=0; };
    while(*arg==' ') arg++;
    if(!*arg){
        if(!g_power.battery_hw){ put("No battery detected (AC power)."); return n; }
        if(!g_power.level_known){ put("Battery present; charge level not readable yet (ACPI AML not implemented)."); return n; }
        char b[8]; int v=g_power.percent,l=0; char t[4]; int ti=0; do{ t[ti++]=(char)('0'+v%10); v/=10; }while(v); while(ti) b[l++]=t[--ti]; b[l]=0;
        put("Battery "); put(b); put("% "); put(g_power.charging?"charging":"discharging"); if(g_power.simulated) put(" (simulated)");
        return n;
    }
    if(arg[0]=='o'&&arg[1]=='f'){ power_sim_off(); put("Battery simulation off."); return n; }
    int pct=0; bool any=false;
    while(*arg>='0'&&*arg<='9'){ pct=pct*10+(*arg-'0'); arg++; any=true; if(pct>1000) break; }
    if(!any){ put("usage: battery [0-100 [charging]] | battery off"); return n; }
    while(*arg==' ') arg++;
    bool chg=(arg[0]=='c');
    power_sim(pct,chg);
    put("Battery simulation set. Look at the taskbar tray.");
    return n;
}

#endif
