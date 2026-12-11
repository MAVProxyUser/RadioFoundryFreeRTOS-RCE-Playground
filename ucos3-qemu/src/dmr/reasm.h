/*
*********************************************************************************************************
*   reasm -- faithful reproduction of the stock DM-32 DMR frame reassembler (bug#2, @0x03024fd8).
*
*   Stock reassembly struct @0x3bfd4 (reversed): buffer @+90 (0x5a), uncapped u32 offset counter @+0x384,
*   received bitmap @+0x388, per-frame max @+0x38a (set by frame type: 7->240 stride12, 8->511 stride18,
*   10->271 stride24), per-fragment size @+0x3b. Per fragment the copy is the byte memcpy @0x2b338; two
*   OOB-write paths, neither bounds the offset:
*     - ACCUMULATION (0x3025064): memcpy(buffer + counter, frag, size); counter += size (0x3025080).
*     - DIRECT OFFSET (0x30250a6): offset = (received seq byte >> 1) * fragsize; memcpy(buffer + offset,..).
*   buffer(+90) -> counter(+0x384) is 0x32a = 810 bytes, so once the offset reaches 810 the copy overwrites
*   the counter field itself -> attacker-controlled counter -> arbitrary write. max @+0x38a is only a
*   bitmap input, NOT a write bound.
*
*   This struct lays those fields at the EXACT stock offsets (compile-time-asserted) so the 810-byte
*   self-hijack reproduces precisely.
*********************************************************************************************************
*/
#ifndef  REASM_H
#define  REASM_H

#include <os.h>

typedef struct reasm {
    CPU_INT08U  rsvd00;                 /* +0x00                                                      */
    CPU_INT08U  active;                 /* +0x01  reassembly-active gate (stock 0x3bfd4+1 == 1)        */
    CPU_INT08U  rsvd02[0x0b - 0x02];    /* +0x02 .. +0x0a                                             */
    CPU_INT08U  path_sel;               /* +0x0b  path select (stock 0x3bfd4+0xb: 1=accum else direct) */
    CPU_INT08U  rsvd0c[0x3b - 0x0c];    /* +0x0c .. +0x3a                                             */
    CPU_INT08U  fragsize;               /* +0x3b  per-fragment size (stock 0x306b... st.b (,0x3b))     */
    CPU_INT08U  rsvd3c[0x5a - 0x3c];    /* +0x3c .. +0x59                                             */
    CPU_INT08U  buffer[0x384 - 0x5a];   /* +0x5a (90) .. +0x383  (810-byte reassembly buffer)         */
    CPU_INT32U  counter;                /* +0x384  UNCAPPED offset counter                            */
    CPU_INT16U  bitmap;                 /* +0x388  received-fragment bitmap                           */
    CPU_INT16U  max;                    /* +0x38a  per-frame max (bitmap input, NOT a write bound)     */
} reasm_t;

void  Reasm_Init     (reasm_t *r);
void  Reasm_SetBurst (reasm_t *r, CPU_INT08U burst);                 /* burst 7/8/10 -> max + stride   */
/* ACCUMULATION path: append a fragment at the running counter (uncapped). */
void  Reasm_Frame    (reasm_t *r, const CPU_INT08U *frag, CPU_INT08U size);
/* DIRECT-OFFSET path: place a fragment at (seq>>1)*fragsize (attacker picks the offset). */
void  Reasm_FrameSeq (reasm_t *r, const CPU_INT08U *frag, CPU_INT08U size, CPU_INT08U seq);

/* FAITHFUL ENTRY modeling the full stock reassembler @0x03024fd8: new-sequence detect, per-sequence gate,
 * burst->max/stride, accumulation-vs-direct-offset select (via path_sel), the OOB copy, the received bitmap,
 * and the completion check -- i.e. the harness drives the bug THROUGH the state machine, not around it. */
void  Reasm_Dispatch (reasm_t *r, CPU_INT08U burst, const CPU_INT08U *frag, CPU_INT08U size, CPU_INT08U seq);
int   Reasm_Complete (const reasm_t *r);   /* non-zero once the expected fragments are all in          */

/* ARBITRARY WRITE: the consequence of the counter self-hijack. Once the counter holds an attacker
 * value, buffer+counter resolves anywhere, so this writes `len` bytes of `data` to the absolute
 * address `abs` via the same buffer+counter memcpy. Models the proven bug#2 write-what-where. */
void  Reasm_ArbWrite (reasm_t *r, CPU_INT32U abs, const CPU_INT08U *data, CPU_INT08U len);

#endif
