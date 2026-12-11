/*
*********************************************************************************************************
*                                              uC/OS-III
*                                   C-SKY (CK803S) port  --  assembly
*                                        GNU C Compiler (csky-elf)
*
*   SPDX-License-Identifier: APACHE-2.0  (derived from Silicon Labs uC/OS-III)
*
*   Context-switch frame (68 bytes / 0x44), reversed 1:1 from the stock DM-32 radio
*   (restore epilogue @0x03002290).  Low -> high address, SP = r14:
*
*       0x00..0x37 : r0 .. r13          (14 words)
*       0x38       : r15 (lr)
*       0x3C       : PSR  (EPSR, cr2)
*       0x40       : PC   (EPC,  cr4)
*
*   Restore idiom (exactly the stock's):
*       ld.w r0,(sp,0x40); mtcr r0,cr<4,0>   ; EPC  = PC
*       ld.w r0,(sp,0x3c); mtcr r0,cr<2,0>   ; EPSR = PSR
*       ld.w r15,(sp,0x38)
*       ldm  r0-r13,(sp)
*       addi sp,sp,68
*       rte
*
*   Task-level switch  : OSCtxSw -> `trap 0` -> OS_CPU_TrapHandler (this file).
*   Int-level switch   : PIC IRQ -> OS_CPU_IntDispatch (this file) -> handler -> OSIntExit -> OSIntCtxSw.
*********************************************************************************************************
*/

    .global  OSStartHighRdy
    .global  OSCtxSw
    .global  OSIntCtxSw
    .global  OS_CPU_IntDispatch
    .global  OS_CPU_TaskReturn
    .global  OS_CPU_IntSavedSP

    .extern  OSRunning
    .extern  OSPrioCur
    .extern  OSPrioHighRdy
    .extern  OSTCBCurPtr
    .extern  OSTCBHighRdyPtr
    .extern  OSTaskSwHook
    .extern  OSIntEnter
    .extern  OSIntExit
    .extern  OS_CPU_ISR_Table            /* software vector table (bsp.c), indexed by PIC source   */
    .extern  OSCfg_ISRStkBasePtr         /* uC/OS-III ISR stack base (&OSCfg_ISRStk[0])            */
    .extern  OSCfg_ISRStkSize            /* uC/OS-III ISR stack size (in CPU_STK words)            */

    .equ     PIC_COW1,     0x17000010    /* PIC: write-only, bit2 = EOI (end source in service) */
    .equ     PIC_COW1_EOI, 0x4

    .text
    .align 2

/*
*********************************************************************************************************
*                                         OSStartHighRdy()
*   Launch the first (highest-ready) task.  Called once by OSStart().
*********************************************************************************************************
*/
OSStartHighRdy:
    mfcr    r0, cr<0, 0>                 /* interrupts off during launch: clear FE(bit4)+IE(bit6)      */
    bclri   r0, 4                        /*   (same mask as the stock critical section @0x1018c)        */
    bclri   r0, 6
    mtcr    r0, cr<0, 0>
    jbsr    OSTaskSwHook
    movi    r1, 1                        /* OSRunning = OS_TRUE                                         */
    lrw     r0, OSRunning
    st.b    r1, (r0, 0)
    lrw     r0, OSTCBHighRdyPtr
    ld.w    r0, (r0, 0)                  /* r0 = OSTCBHighRdyPtr                                        */
    ld.w    r14, (r0, 0)                 /* sp = OSTCBHighRdyPtr->StkPtr (StkPtr @ TCB+0)               */
    ld.w    r0, (r14, 0x40)             /* PC                                                           */
    mtcr    r0, cr<4, 0>                 /* EPC  = PC                                                   */
    ld.w    r0, (r14, 0x3c)             /* PSR                                                          */
    mtcr    r0, cr<2, 0>                 /* EPSR = PSR                                                  */
    ld.w    r15, (r14, 0x38)            /* r15 (lr)                                                     */
    ldm     r0-r13, (r14)                /* r0..r13                                                     */
    addi    r14, r14, 68                 /* pop the 68-byte frame                                       */
    rte                                  /* -> task entry                                              */

/*
*********************************************************************************************************
*                                             OSCtxSw()
*   Task-level context switch -- a PLAIN FUNCTION (bsr-called by OSSched via OS_TASK_SW()), modeled 1:1
*   on the stock @0x300225c.  The stock image contains NO `trap` instruction; the voluntary switch is
*   not exception-driven.  OSCtxSw builds the 68-byte frame by hand, storing r15 (the caller's return
*   address) in BOTH the LR slot (0x38) and the PC slot (0x40) so the task later resumes by "returning"
*   to its OSSched caller, and the current PSR (EPSR=cr2, kept fresh by every restore's `mtcr cr2`) in
*   the PSR slot (0x3c).  It then saves SP to the TCB, swaps to the highest-ready task, and `rte`s in.
*
*   (A task PREEMPTED by an IRQ instead gets its real EPC stored at 0x40 by OS_CPU_IntDispatch; both
*   frame formats are identical, so the restore path is shared -- exactly as on the stock.)
*********************************************************************************************************
*/
OSCtxSw:
    subi    r14, r14, 68                 /* build the 68-byte frame on the current task's stack        */
    stm     r0-r13, (r14)
    st.w    r15, (r14, 0x38)             /* LR slot = r15                                               */
    mfcr    r0, cr<2, 0>                 /* PSR slot = EPSR (the task's PSR; set by its last restore)   */
    st.w    r0, (r14, 0x3c)
    st.w    r15, (r14, 0x40)             /* PC slot = r15 -> resume at the OSSched caller (stock 0x300226c) */
    lrw     r1, OSTCBCurPtr              /* OSTCBCurPtr->StkPtr = sp                                    */
    ld.w    r1, (r1, 0)
    st.w    r14, (r1, 0)
    jbsr    OSTaskSwHook                 /* hook sees old cur vs new highrdy (before the swap)          */
    lrw     r0, OSPrioHighRdy            /* OSPrioCur = OSPrioHighRdy                                   */
    ld.b    r1, (r0, 0)
    lrw     r0, OSPrioCur
    st.b    r1, (r0, 0)
    lrw     r0, OSTCBHighRdyPtr          /* OSTCBCurPtr = OSTCBHighRdyPtr                               */
    ld.w    r1, (r0, 0)
    lrw     r0, OSTCBCurPtr
    st.w    r1, (r0, 0)
    ld.w    r14, (r1, 0)                 /* sp = new TCB->StkPtr                                        */
    ld.w    r0, (r14, 0x40)
    mtcr    r0, cr<4, 0>
    ld.w    r0, (r14, 0x3c)
    mtcr    r0, cr<2, 0>
    ld.w    r15, (r14, 0x38)
    ldm     r0-r13, (r14)
    addi    r14, r14, 68
    rte

/*
*********************************************************************************************************
*                                            OSIntCtxSw()
*   Interrupt-level switch, modeled on the stock (which effects the switch via a scratch SP slot and
*   lets the common dispatcher do the register restore).  Called from OSIntExit inside the dispatcher.
*   It commits the interrupted task's SP (parked in OS_CPU_IntSavedSP) to its TCB, swaps the current
*   pointers to the highest-ready task, loads that task's SP back into OS_CPU_IntSavedSP, then RETURNS
*   to the dispatcher (whose epilogue restores from OS_CPU_IntSavedSP and rte's).  No rte here.
*
*   IMPORTANT: this returns via `rts`, so r15 (the return into OSIntExit) MUST survive the jbsr to
*   OSTaskSwHook (which clobbers r15).  Save/restore it around the body.  (OS_CPU_TrapHandler and the
*   dispatcher below end in `rte`, not `rts`, so they don't need this.)
*********************************************************************************************************
*/
OSIntCtxSw:
    subi    r14, r14, 4                  /* push r15 (jbsr OSTaskSwHook clobbers it)                    */
    st.w    r15, (r14, 0)
    lrw     r0, OS_CPU_IntSavedSP        /* r0 = interrupted (old) task SP                              */
    ld.w    r0, (r0, 0)
    lrw     r1, OSTCBCurPtr              /* OSTCBCurPtr->StkPtr = old SP                                */
    ld.w    r1, (r1, 0)
    st.w    r0, (r1, 0)
    jbsr    OSTaskSwHook
    lrw     r0, OSPrioHighRdy            /* OSPrioCur = OSPrioHighRdy                                   */
    ld.b    r1, (r0, 0)
    lrw     r0, OSPrioCur
    st.b    r1, (r0, 0)
    lrw     r0, OSTCBHighRdyPtr          /* OSTCBCurPtr = OSTCBHighRdyPtr                               */
    ld.w    r1, (r0, 0)
    lrw     r0, OSTCBCurPtr
    st.w    r1, (r0, 0)
    ld.w    r0, (r1, 0)                  /* new task SP                                                 */
    lrw     r1, OS_CPU_IntSavedSP        /* OS_CPU_IntSavedSP = new task SP                             */
    st.w    r0, (r1, 0)
    ld.w    r15, (r14, 0)                /* pop r15                                                     */
    addi    r14, r14, 4
    rts                                  /* return to the dispatcher (it restores + rte's)             */

/*
*********************************************************************************************************
*                                         OS_CPU_IntDispatch
*   Common interrupt prologue/epilogue, modeled 1:1 on the stock dispatcher @0x1064a.  The VBR routes
*   EVERY PIC-delivered vector (32..63) here.  On entry the CPU has saved PC->EPC(cr4), PSR->EPSR(cr2)
*   and disabled IE.  Steps (stock addresses in comments):
*     - save the 68-byte frame on the interrupted task's stack        (stock 0x1064c)
*     - park the interrupted SP in OS_CPU_IntSavedSP                   (stock 0x10664, scratch slot)
*     - switch SP to the top of the uC/OS-III ISR stack OSCfg_ISRStk  (stock 0x10668, lrw r14,0x4b4f0)
*     - OSIntEnter                                                     (stock 0x1066c)
*     - PIC EOI (end the source in service)                           (stock 0x10674)
*     - source = PSR_VEC - 32; call OS_CPU_ISR_Table[source](source)  (stock 0x10676..0x1068a)
*     - OSIntExit (may call OSIntCtxSw, which updates OS_CPU_IntSavedSP and returns) (stock 0x1068c)
*     - SP = OS_CPU_IntSavedSP; restore the frame; rte               (stock 0x10690..rte)
*********************************************************************************************************
*/
OS_CPU_IntDispatch:
    subi    r14, r14, 68                 /* frame on the interrupted task's stack                      */
    stm     r0-r13, (r14)
    st.w    r15, (r14, 0x38)
    mfcr    r0, cr<2, 0>                 /* EPSR                                                        */
    st.w    r0, (r14, 0x3c)
    mfcr    r0, cr<4, 0>                 /* EPC                                                         */
    st.w    r0, (r14, 0x40)
    lrw     r0, OS_CPU_IntSavedSP        /* park interrupted SP in the scratch slot                    */
    st.w    r14, (r0, 0)
                                         /* switch SP to the TOP of the uC/OS-III ISR stack           */
    lrw     r0, OSCfg_ISRStkBasePtr      /*   (OSCfg_ISRStk) -- the canonical stack the stock uses     */
    ld.w    r14, (r0, 0)                 /* r14 = &OSCfg_ISRStk[0] (base, lowest addr)                 */
    lrw     r0, OSCfg_ISRStkSize
    ld.w    r0, (r0, 0)                  /* r0 = size in CPU_STK words                                 */
    lsli    r0, r0, 2                    /* size * 4 = bytes                                           */
    addu    r14, r14, r0                 /* r14 = top of OSCfg_ISRStk (stack grows down from here)     */
    jbsr    OSIntEnter
    lrw     r0, PIC_COW1                 /* PIC EOI (end the source in service)                        */
    movi    r1, PIC_COW1_EOI
    st.w    r1, (r0, 0)
    mfcr    r0, cr<0, 0>                 /* PSR                                                         */
    lsri    r0, r0, 16
    sextb   r0, r0                       /* r0 = PSR_VEC (bits 16..23)                                 */
    subi    r0, r0, 32                   /* r0 = PIC source index (vector - 32)                        */
    lrw     r1, OS_CPU_ISR_Table
    lsli    r2, r0, 2                    /* source * 4                                                 */
    addu    r1, r1, r2
    ld.w    r1, (r1, 0)                  /* handler = OS_CPU_ISR_Table[source]                         */
    jsr     r1                           /* call handler(source)  (r0 = source)                        */
    jbsr    OSIntExit                    /* may call OSIntCtxSw -> updates OS_CPU_IntSavedSP, returns   */
    lrw     r0, OS_CPU_IntSavedSP        /* SP = saved (old task, or new task if OSIntExit switched)    */
    ld.w    r14, (r0, 0)
    ld.w    r0, (r14, 0x40)
    mtcr    r0, cr<4, 0>
    ld.w    r0, (r14, 0x3c)
    mtcr    r0, cr<2, 0>
    ld.w    r15, (r14, 0x38)
    ldm     r0-r13, (r14)
    addi    r14, r14, 68
    rte

/*
*********************************************************************************************************
*                                         OS_CPU_TaskReturn
*   A task should never return.  If one does, its LR points here: trap in a spin loop.
*********************************************************************************************************
*/
OS_CPU_TaskReturn:
    br      OS_CPU_TaskReturn

/*
*********************************************************************************************************
*   Interrupted-SP scratch slot (stock scratch @0x18000bcc).  OS_CPU_IntDispatch parks the interrupted
*   task's SP here, then runs the ISR body on the uC/OS-III ISR stack (OSCfg_ISRStk; stock @0x4b4f0),
*   not the interrupted task's stack.  Interrupts stay disabled through the ISR (no nesting).
*********************************************************************************************************
*/
    .section .bss, "aw", @nobits
    .align 3
OS_CPU_IntSavedSP:
    .space 4                             /* parked interrupted-task SP                                 */

    .end
