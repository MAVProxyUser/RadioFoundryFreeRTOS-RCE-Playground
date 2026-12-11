/*
*********************************************************************************************************
*   aprs -- faithful reproduction of the stock DM-32 APRS receive-store path (bug#1).
*
*   Stock chain (reversed): RX -> cds staging struct @0x3ed78 {u16 len @+0, data @+2 (0x3ed7a)} -> the
*   caller @0x3062e88 reads len = *(u16)0x3ed78 and calls addAprsRecord(src=0x3ed7a, len) with NO clamp,
*   gated only by `if ([0x3e08c+0x11] & 4) skip`. addAprsRecord @0x03061fdc copies `len` bytes into an
*   80-byte STACK buffer via the byte memcpy @0x2b338 (no null-stop, no bound). Saved r15 sits at
*   buffer+116, so len >= ~120 overwrites the return address.
*
*   This module mirrors that exactly: Aprs_Stage() fills the staging (no clamp), Aprs_Classify() applies
*   the enable-flag gate and calls the vulnerable addAprsRecord(). The exact buffer->r15 distance in the
*   testbed is reported by the crash-capture oracle (compiler-dependent; stock = 116).
*********************************************************************************************************
*/
#ifndef  APRS_H
#define  APRS_H

#include <os.h>

void  Aprs_Init     (void);
void  Aprs_SetRxEnable(int en);                                   /* the [0x3e08c+0x11]&4 gate         */
void  Aprs_Stage    (const CPU_INT08U *record, CPU_INT16U len);   /* fill staging (UNCLAMPED len)      */
void  Aprs_Classify (void);                                       /* gate -> addAprsRecord (bug#1)     */

/* the vulnerable function (aprs_vuln.S) -- stock-exact frame: buffer->saved-r15 = 116 */
void  addAprsRecord (const CPU_INT08U *src, CPU_INT16U len);
/* the C record-array helper addAprsRecord calls before the unclamped copy (count<=50 + count*80 slot) */
void  Aprs_RecordStore (const CPU_INT08U *src, CPU_INT16U len);

#endif
