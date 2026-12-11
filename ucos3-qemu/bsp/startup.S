/* CK803S (C-SKY ABIv2) startup for QEMU -M dm32. Runs XIP from flash @0x03001000
 * (the board's reset entry = word at flash+0x04). Copies .data flash->IRAM, zeros .bss,
 * sets SP, calls main(). */
    .section .text.boot, "ax"
    .global _start
    .type   _start, @function
_start:
    lrw     r14, _estack            /* sp = top of IRAM stack */

    /* copy .data: LMA (_etext, in flash) -> VMA (_data_start.._data_end, in IRAM) */
    lrw     r0, _etext
    lrw     r1, _data_start
    lrw     r2, _data_end
.Ldata:
    cmphs   r1, r2                  /* while r1 < r2 */
    bt      .Lbss
    ld.w    r3, (r0)
    st.w    r3, (r1)
    addi    r0, r0, 4
    addi    r1, r1, 4
    br      .Ldata

.Lbss:
    lrw     r0, __bss_start
    lrw     r1, __bss_end
    movi    r2, 0
.Lbz:
    cmphs   r0, r1
    bt      .Lsetup
    st.w    r2, (r0)
    addi    r0, r0, 4
    br      .Lbz

.Lsetup:
    /* VBR = vector table base (exceptions/IRQs fetch handler addr from VBR + idx*4) */
    lrw     r0, _vector_table
    mtcr    r0, cr<1, 0>            /* cr1 = VBR */

    /* Capture a running supervisor PSR with EE+IE set; OSTaskStkInit uses it as the
     * initial task PSR so every task launches with interrupts enabled.  No interrupt
     * source is unmasked yet (PIC resets all-masked), so enabling IE here is safe. */
    psrset  ee, ie
    mfcr    r0, cr<0, 0>            /* r0 = PSR (EE+IE set) */
    lrw     r1, OS_CPU_PSR_Init
    st.w    r0, (r1)
    psrclr  ie                      /* back to ints-off until OSStart launches task 1 */

.Lcall:
    jbsr    main
.Lhang:
    br      .Lhang
    .size   _start, .-_start
