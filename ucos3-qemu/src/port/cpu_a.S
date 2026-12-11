/*
*********************************************************************************************************
*                                      uC/CPU  --  C-SKY (CK803S) port
*                                           GNU C Compiler (csky-elf)
*
*   SPDX-License-Identifier: APACHE-2.0  (derived from Silicon Labs uC/CPU)
*
*   Critical-section primitives for the STATUS_LOCAL method.
*   C-SKY ABIv2: return value / first arg in r0; SP = r14; LR = r15; return = rts.
*   PSR = control register cr0; the IE bit is manipulated with psrclr/psrset.
*********************************************************************************************************
*/

    .global  CPU_SR_Save
    .global  CPU_SR_Restore
    .global  CPU_IntDis
    .global  CPU_IntEn

    .text
    .align 2

/*
* void  CPU_IntDis(void);   -- disable interrupts (no save)
*/
CPU_IntDis:
    mfcr    r0, cr<0, 0>        /* disable BOTH normal (IE=bit6) and fast (FE=bit4) interrupts */
    bclri   r0, 4               /*   -- same mask as the stock's critical-enter @0x1018c         */
    bclri   r0, 6
    mtcr    r0, cr<0, 0>
    rts

/*
* void  CPU_IntEn(void);    -- enable interrupts (no restore); inverse of CPU_IntDis (sets FE+IE)
*/
CPU_IntEn:
    mfcr    r0, cr<0, 0>
    bseti   r0, 4               /* set FE (bit4)                                                */
    bseti   r0, 6               /* set IE (bit6)                                                */
    mtcr    r0, cr<0, 0>
    rts

/*
* CPU_SR  CPU_SR_Save(void);
*   Byte-identical to the stock's inline critical-enter @0x1018c: return the current PSR (cr0)
*   in r0, then disable interrupts by clearing PSR bits 4 and 6 and writing it back.
*/
CPU_SR_Save:
    mfcr    r0, cr<0, 0>        /* r0 = PSR (return value = old PSR)          */
    mov     r1, r0
    bclri   r1, 4               /* clear PSR bit 4   (stock @0x1018c)         */
    bclri   r1, 6               /* clear PSR bit 6 = IE                       */
    mtcr    r1, cr<0, 0>        /* write back -> interrupts disabled          */
    rts

/*
* void  CPU_SR_Restore(CPU_SR cpu_sr);
*   Restore PSR (cr0) from r0 (re-enables interrupts iff the saved PSR had IE).
*/
CPU_SR_Restore:
    mtcr    r0, cr<0, 0>        /* PSR = r0                                   */
    rts

    .end
