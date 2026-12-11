/*
*  OS_CPU_FaultHandler -- crash-capture oracle for the exploit harness.
*
*  The stock's fault vectors are naked `br .` spins (0x0300107e..); this testbed instead CAPTURES the
*  fault and reports it before spinning, so an overflow is observable. On a CPU fault the hardware has
*  set EPC (cr4) = the faulting PC and EPSR (cr2) = the faulting PSR, with the fault number in PSR_VEC
*  (PSR bits 16..23). For a bug#1 stack smash, `rts` jumps to the corrupted saved r15 and the CPU faults
*  FETCHING there, so EPC == the bytes the overflow landed on the return address == proof of PC control.
*
*  Reports via BSP_FaultReport(epc, epsr, vec) then spins (reproducing the real hard lock, after the
*  oracle output).
*/
    .global  OS_CPU_FaultHandler
    .extern  BSP_FaultReport

    .text
    .align 2
OS_CPU_FaultHandler:
    mfcr    r0, cr<4, 0>        /* r0 = EPC   (faulting PC = corrupted r15 for bug#1)  [arg0]          */
    mfcr    r1, cr<2, 0>        /* r1 = EPSR  (faulting PSR)                            [arg1]          */
    mfcr    r2, cr<0, 0>        /* r2 = PSR                                                            */
    lsri    r2, r2, 16
    sextb   r2, r2              /* r2 = PSR_VEC (fault number: 1=misalign 2=access 4=illegal) [arg2]   */
    jbsr    BSP_FaultReport     /* report(epc, epsr, vec) -- runs on the faulted task's stack, IE off  */
.Lfault_spin:
    br      .Lfault_spin        /* then spin (the real hard lock, after the oracle has printed)        */

    .end
