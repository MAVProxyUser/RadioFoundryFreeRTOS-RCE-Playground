/*
*********************************************************************************************************
*   aprs_vuln.S -- addAprsRecord, the bug#1 vulnerable function, with the stock's EXACT stack frame so the
*   overflow geometry is 1:1 (buffer -> saved-r15 distance = 116, matching stock 0x03061fdc), not whatever
*   a C compiler happens to lay out.
*
*   Stock prologue (0x03061fdc):  push r4-r11,r15 ; subi sp,100
*     -> the 9 saved regs (r4-r11,r15) sit at sp+100..sp+132, with the saved r15 at sp+132.
*     -> the 80-byte sink buffer is at sp+16.
*     -> so buffer(sp+16) -> saved-r15(sp+132) = 116 bytes, exactly as on the radio.
*
*   An unclamped hmemcpy(buf, src, len) of len > 116 overwrites the saved r15; the `pop r4-r11,r15`
*   epilogue restores that (corrupted) r15 and returns into it -> the crash-capture oracle reports
*   EPC = the bytes that landed at offset 116 (for the ramp rec[i]=i that is 0x77767574).
*
*   The record-array bookkeeping (count<=50 gate, the count*80 slot store) is done by the C helper
*   Aprs_RecordStore(); the unclamped copy uses the shared byte primitive hmemcpy() (= stock memcpy 0x2b338).
*********************************************************************************************************
*/
    .text
    .align  2
    .globl  addAprsRecord
    .type   addAprsRecord, @function
addAprsRecord:                      /* r0 = src, r1 = len */
    push    r4-r11, r15             /* stock prologue: saves r4-r11,r15                                 */
    subi    r14, r14, 100           /* stock frame: buf @ sp+16, saved-r15 @ sp+132 (distance 116)      */

    st.w    r0, (r14, 8)            /* src  @ sp+8   (stock)                                            */
    zexth   r1, r1
    st.w    r1, (r14, 0xc)          /* len  @ sp+0xc (stock, zero-extended)                             */

    /* ---- record-array store (count<=50 + the count*80 slot) via the C helper ---- */
    ld.w    r0, (r14, 8)           /* src                                                              */
    ld.w    r1, (r14, 0xc)         /* len                                                              */
    bsr     Aprs_RecordStore

    /* ---- THE vulnerable copy: hmemcpy(buf = sp+16, src, len) -- unclamped len ---- */
    addi    r0, r14, 16            /* dest = buf @ sp+16                                               */
    ld.w    r1, (r14, 8)           /* src                                                              */
    ld.w    r2, (r14, 0xc)         /* len (attacker-controlled; no bound)                              */
    bsr     hmemcpy                /* overflow: len > 116 smashes the saved r15 @ sp+132               */

    /* ---- stock epilogue: restore + return into the (possibly corrupted) saved r15 ---- */
    addi    r14, r14, 100
    pop     r4-r11, r15            /* loads saved r15 (overflowed) and returns to it                   */
    .size   addAprsRecord, .-addAprsRecord
