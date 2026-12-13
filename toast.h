/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef TOAST_H
#define TOAST_H
#include <stdint.h>
/* Notification balloons (bottom-right). State and drawing live in shell.cpp. */
void ToastPush(const char* title,const char* msg,uint32_t accent=0x4A90E2);
#endif
