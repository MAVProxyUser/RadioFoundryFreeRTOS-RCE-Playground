/*
*  hmem -- the harness byte copy primitive, faithful to the stock's single memcpy @0x2b338:
*  copies exactly `len` bytes (dst[i]=src[i]), NO null-stop and NO bound check. Both the APRS and the
*  DMR-reassembly bugs funnel their overflow through this, exactly as the stock funnels both through
*  0x2b338. It is a REAL (non-inlined) function so callers bsr to it and therefore push/save r15 on
*  their own frame -- matching the stock addAprsRecord's `push r4-r11,r15` prologue, so an overflow
*  reaches the caller's OWN saved return address just as on the radio.
*/
#ifndef  HMEM_H
#define  HMEM_H

#include <os.h>

void  hmemcpy (CPU_INT08U *dst, const CPU_INT08U *src, CPU_INT32U len);

#endif
