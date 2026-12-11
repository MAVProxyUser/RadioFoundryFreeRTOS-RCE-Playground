/*
*  CK803S exception/interrupt vector table for QEMU -M dm32.
*
*  The CPU fetches a handler ADDRESS from VBR + exception_index*4 (csky_cpu_do_interrupt:
*  env->pc = *(vbr + idx*4)).  Index assignments on this core / board:
*     0   reset            (board actually boots via the flash header word, not this entry)
*     32..63  all PIC-delivered vectors -> OS_CPU_IntDispatch (common prologue; it reads PSR_VEC-32
*             and calls OS_CPU_ISR_Table[src]; the DW timer ch0 = PIC source 1 -> CPU vector 33)
*  Task-level switching (OSCtxSw) is a plain FUNCTION, not a trap -- the stock image has no `trap`
*  instruction -- so no exception vector is used for it.  All non-PIC entries spin so a stray
*  exception is obvious under gdb.
*/

    .global  _vector_table
    .extern  _start
    .extern  OS_CPU_IntDispatch
    .extern  OS_CPU_FaultHandler

    .section .vectors, "a"
    .align 10                      /* 1024-byte aligned vector base */
_vector_table:
    .long   _start                 /* 0  reset                                   */
    .rept 31
    .long   OS_CPU_FaultHandler    /* 1..31 CPU exceptions -> crash-capture oracle (stock: br. spins) */
    .endr
    .rept 32
    .long   OS_CPU_IntDispatch     /* 32..63 : all PIC-delivered vectors -> common dispatcher
                                    *          (it reads PSR_VEC-32 and calls OS_CPU_ISR_Table[src]) */
    .endr

    .text
    .align 2
    .global _cpu_default_handler
    .type   _cpu_default_handler, @function
_cpu_default_handler:
    br      _cpu_default_handler
    .size   _cpu_default_handler, .-_cpu_default_handler

    .end
