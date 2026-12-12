/* SPDX-License-Identifier: MIT
 * CK803S exception/interrupt vector table for QEMU -M dm32, FreeRTOS build.
 *
 * The CPU fetches a handler ADDRESS from VBR + exception_index*4. On this board:
 *   0        reset   -> _start (the board actually boots via the flash header word)
 *   1..31    CPU exceptions -> hrc_fault_entry (portasm.S): dump frame, crash oracle
 *   32..95   all PIC-delivered vectors -> hrc_irq_entry (portasm.S): common entry;
 *            it reads (PSR_VEC-32), does the PIC EOI, and jsr's hrc_irq_table[src].
 *            The DW timer ch0 = PIC source 1 -> CPU vector 33.
 *
 * Unlike the uC/OS-III build (which routed PIC vectors to OS_CPU_IntDispatch),
 * the FreeRTOS port owns the common interrupt entry; the table below just points
 * every PIC vector at it.
 */
    .global  _vector_table
    .extern  _start
    .extern  hrc_irq_entry
    .extern  hrc_fault_entry

    .section .vectors, "a"
    .align 10                      /* 1024-byte aligned vector base */
_vector_table:
    .long   _start                 /* 0  reset */
    .rept 31
    .long   hrc_fault_entry        /* 1..31  CPU exceptions -> crash-capture oracle */
    .endr
    .rept 64
    .long   hrc_irq_entry          /* 32..95 PIC vectors -> FreeRTOS common entry */
    .endr

    .end
