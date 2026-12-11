/*
*********************************************************************************************************
*                                              uC/OS-III
*                                        C-SKY (CK803S) port
*                                         GNU C Compiler (csky-elf)
*
*   SPDX-License-Identifier: APACHE-2.0  (derived from Silicon Labs uC/OS-III)
*
*   Context switch is driven by a synchronous software trap (`trap 0`) at task level; the
*   timer-tick ISR performs interrupt-level switches directly in its epilogue.
*********************************************************************************************************
*/

#ifndef  _OS_CPU_H
#define  _OS_CPU_H

#ifdef   OS_CPU_GLOBALS
#define  OS_CPU_EXT
#else
#define  OS_CPU_EXT  extern
#endif

#ifdef __cplusplus
extern  "C" {
#endif

#define  OS_TASK_SW()         OSCtxSw()

#if      OS_CFG_TS_EN == 1u
#define  OS_TS_GET()               (CPU_TS)CPU_TS_TmrRd()
#else
#define  OS_TS_GET()               (CPU_TS)0u
#endif

#if (CPU_CFG_TS_32_EN    > 0u) && \
    (CPU_CFG_TS_TMR_SIZE < CPU_WORD_SIZE_32)
#error  "cpu_cfg.h, CPU_CFG_TS_TMR_SIZE MUST be >= CPU_WORD_SIZE_32"
#endif

void  OSCtxSw        (void);
void  OSIntCtxSw     (void);
void  OSStartHighRdy (void);

                                                    /* Low-level ISR entry point (os_cpu_a.S).          */
void  OS_CPU_IntDispatch (void);                    /* common PIC prologue (vec 32..63) -> sw table.    */

                                                    /* Software interrupt vector table (bsp.c).         */
typedef  void (*OS_CPU_ISR_FNCT)(CPU_INT32U src);   /* a PIC-source handler, called with its source #.  */
void  OS_CPU_ISR_TblInit (void);                    /* set every source to the default handler.         */
void  OS_CPU_ISR_Reg     (CPU_INT32U src, OS_CPU_ISR_FNCT fn);

#ifdef __cplusplus
}
#endif

#endif
