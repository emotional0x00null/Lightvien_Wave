/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef CLOCK_H
#define CLOCK_H
/*
 * kernel/clock.h — RTC (Real Time Clock) okuyucu
 * CMOS RTC: port 0x70 (index), 0x71 (data)
 */
#include <stdint.h>

static uint8_t rtc_read(uint8_t reg){
    __asm__ volatile("outb %0,%1"::"a"(reg),"Nd"((uint16_t)0x70));
    uint8_t v;
    __asm__ volatile("inb %1,%0":"=a"(v):"Nd"((uint16_t)0x71));
    return v;
}
static int rtc_updating(){
    __asm__ volatile("outb %0,%1"::"a"((uint8_t)0x0A),"Nd"((uint16_t)0x70));
    uint8_t v;
    __asm__ volatile("inb %1,%0":"=a"(v):"Nd"((uint16_t)0x71));
    return (v>>7)&1;
}
static uint8_t bcd2bin(uint8_t b){ return (b>>4)*10+(b&0xF); }

struct RtcTime {
    uint8_t hour, min, sec;
    uint8_t day, month;
    uint16_t year;
};

static RtcTime rtc_get(){
    /* Update geçiş sırasında okuma yapma */
    while(rtc_updating());
    uint8_t statusB = 0;
    {
        __asm__ volatile("outb %0,%1"::"a"((uint8_t)0x0B),"Nd"((uint16_t)0x70));
        __asm__ volatile("inb %1,%0":"=a"(statusB):"Nd"((uint16_t)0x71));
    }
    bool bcd = !(statusB & 0x04);

    RtcTime t;
    t.sec   = rtc_read(0x00);
    t.min   = rtc_read(0x02);
    uint8_t hour_raw=rtc_read(0x04);
    int pm=(hour_raw&0x80u)!=0;
    hour_raw&=0x7Fu;
    t.day   = rtc_read(0x07);
    t.month = rtc_read(0x08);
    uint8_t yr = rtc_read(0x09);

    if(bcd){ t.sec=bcd2bin(t.sec); t.min=bcd2bin(t.min);
             hour_raw=bcd2bin(hour_raw); t.day=bcd2bin(t.day);
             t.month=bcd2bin(t.month); yr=bcd2bin(yr); }

    if(statusB&0x02u){
        t.hour=hour_raw;
        if(pm) t.hour=(uint8_t)((t.hour%12u)+12u);
    } else t.hour=hour_raw;

    t.year = (uint16_t)(yr < 70 ? 2000+yr : 1900+yr);
    return t;
}

static uint64_t rtc_unix_seconds(){
    RtcTime t=rtc_get();
    uint64_t days=0;
    for(uint32_t year=1970;year<t.year;year++)
        days+=((year%4u==0u && (year%100u!=0u || year%400u==0u))?366u:365u);
    static const uint8_t month_days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    for(uint8_t month=1;month<t.month && month<=12;month++){
        days+=month_days[month-1];
        if(month==2 && (t.year%4u==0u && (t.year%100u!=0u || t.year%400u==0u))) days++;
    }
    if(t.day) days+=(uint64_t)t.day-1u;
    return days*86400ULL+(uint64_t)t.hour*3600ULL+(uint64_t)t.min*60ULL+t.sec;
}

/* 2-digit string yardımcısı */
static void rtc_2d(uint8_t v, char* buf){
    buf[0]='0'+v/10; buf[1]='0'+v%10; buf[2]=0;
}

#endif
