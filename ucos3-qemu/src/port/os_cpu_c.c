/*
*********************************************************************************************************
*                                              uC/OS-III
*                                   C-SKY (CK803S) port  --  C code
*                                        GNU C Compiler (csky-elf)
*
*   SPDX-License-Identifier: APACHE-2.0  (derived from Silicon Labs uC/OS-III)
*
*   OSTaskStkInit builds the stock DM-32's 68-byte (0x44) C-SKY task context frame, reversed
*   1:1 from the stock restore epilogue @0x03002290:
*
*       offset 0x00..0x37 : r0, r1, ..., r13      (14 words; r0 = task argument)
*       offset 0x38       : r15 (lr)              (task-return trap)
*       offset 0x3C       : PSR  (EPSR, cr2)      (interrupts enabled)
*       offset 0x40       : PC   (EPC,  cr4)      (task entry)
*
*   The initial PSR is captured from the running supervisor PSR at boot (OS_CPU_PSR_Init,
*   set in bsp/startup.S with EE+IE forced on) so the value is a known-good CK803S PSR rather
*   than a hand-assembled bit pattern.
*********************************************************************************************************
*/

#define   OS_CPU_GLOBALS
#include  <os.h>

#ifdef __cplusplus
extern  "C" {
#endif

/*
*********************************************************************************************************
*                          Initial task PSR (captured at boot by bsp/startup.S)
*********************************************************************************************************
*/

extern  CPU_INT32U  OS_CPU_PSR_Init;          /* running PSR (EE+IE set) captured in startup.S         */
extern  void        OS_CPU_TaskReturn(void);  /* task-return stub (os_cpu_a.S)                         */

/*
*********************************************************************************************************
*                                      OS INITIALIZATION HOOK
*********************************************************************************************************
*/

void  OSInitHook (void)
{
}

/*
*********************************************************************************************************
*                                         IDLE TASK HOOK
*********************************************************************************************************
*/

void  OSIdleTaskHook (void)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppIdleTaskHookPtr != (OS_APP_HOOK_VOID)0) {
        (*OS_AppIdleTaskHookPtr)();
    }
#endif
}

/*
*********************************************************************************************************
*                                       STATISTIC TASK HOOK
*********************************************************************************************************
*/

void  OSStatTaskHook (void)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppStatTaskHookPtr != (OS_APP_HOOK_VOID)0) {
        (*OS_AppStatTaskHookPtr)();
    }
#endif
}

/*
*********************************************************************************************************
*                                         TASK CREATION HOOK
*********************************************************************************************************
*/

void  OSTaskCreateHook (OS_TCB  *p_tcb)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppTaskCreateHookPtr != (OS_APP_HOOK_TCB)0) {
        (*OS_AppTaskCreateHookPtr)(p_tcb);
    }
#else
    (void)p_tcb;
#endif
}

/*
*********************************************************************************************************
*                                         TASK DELETION HOOK
*********************************************************************************************************
*/

void  OSTaskDelHook (OS_TCB  *p_tcb)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppTaskDelHookPtr != (OS_APP_HOOK_TCB)0) {
        (*OS_AppTaskDelHookPtr)(p_tcb);
    }
#else
    (void)p_tcb;
#endif
}

/*
*********************************************************************************************************
*                                          TASK RETURN HOOK
*********************************************************************************************************
*/

void  OSTaskReturnHook (OS_TCB  *p_tcb)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppTaskReturnHookPtr != (OS_APP_HOOK_TCB)0) {
        (*OS_AppTaskReturnHookPtr)(p_tcb);
    }
#else
    (void)p_tcb;
#endif
}

/*
*********************************************************************************************************
*                                        TASK SWITCH HOOK
*********************************************************************************************************
*/

void  OSTaskSwHook (void)
{
#if OS_CFG_TASK_PROFILE_EN > 0u
    CPU_TS  ts;
#endif
#ifdef  CPU_CFG_INT_DIS_MEAS_EN
    CPU_TS  int_dis_time;
#endif

#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppTaskSwHookPtr != (OS_APP_HOOK_VOID)0) {
        (*OS_AppTaskSwHookPtr)();
    }
#endif

#if OS_CFG_TASK_PROFILE_EN > 0u
    ts = OS_TS_GET();
    if (OSTCBCurPtr != OSTCBHighRdyPtr) {
        OSTCBCurPtr->CyclesDelta  = ts - OSTCBCurPtr->CyclesStart;
        OSTCBCurPtr->CyclesTotal += (OS_CYCLES)OSTCBCurPtr->CyclesDelta;
    }
    OSTCBHighRdyPtr->CyclesStart = ts;
#endif

#ifdef  CPU_CFG_INT_DIS_MEAS_EN
    int_dis_time = CPU_IntDisMeasMaxCurReset();
    if (int_dis_time > OSTCBCurPtr->IntDisTimeMax) {
        OSTCBCurPtr->IntDisTimeMax = int_dis_time;
    }
#endif

#if OS_CFG_SCHED_LOCK_TIME_MEAS_EN > 0u
    if (OSSchedLockTimeMaxCur > OSTCBCurPtr->SchedLockTimeMax) {
        OSTCBCurPtr->SchedLockTimeMax = OSSchedLockTimeMaxCur;
    }
    OSSchedLockTimeMaxCur = (CPU_TS)0;
#endif
}

/*
*********************************************************************************************************
*                                           TICK HOOK
*********************************************************************************************************
*/

void  OSTimeTickHook (void)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppTimeTickHookPtr != (OS_APP_HOOK_VOID)0) {
        (*OS_AppTimeTickHookPtr)();
    }
#endif
}

/*
*********************************************************************************************************
*                                         REDZONE HIT HOOK
*********************************************************************************************************
*/

#if OS_CFG_TASK_STK_REDZONE_EN > 0u
void  OSRedzoneHitHook (OS_TCB  *p_tcb)
{
#if OS_CFG_APP_HOOKS_EN > 0u
    if (OS_AppRedzoneHitHookPtr != (OS_APP_HOOK_TCB)0) {
        (*OS_AppRedzoneHitHookPtr)(p_tcb);
    }
#endif
    (void)p_tcb;
    CPU_SW_EXCEPTION(;);
}
#endif

/*
*********************************************************************************************************
*                                          OSTaskStkInit()
*
* Build the stock DM-32 68-byte C-SKY context frame on the task's stack and return the resulting
* stack pointer (the value stored in OS_TCB.StkPtr, loaded by OSStartHighRdy / the ctx-switch epilogue).
*********************************************************************************************************
*/

CPU_STK  *OSTaskStkInit (OS_TASK_PTR    p_task,
                         void          *p_arg,
                         CPU_STK       *p_stk_base,
                         CPU_STK       *p_stk_limit,
                         CPU_STK_SIZE   stk_size,
                         OS_OPT         opt)
{
    CPU_STK  *p_stk;

    (void)p_stk_limit;
    (void)opt;

    p_stk = &p_stk_base[stk_size];                 /* top of stack                                     */
    p_stk = (CPU_STK *)((CPU_STK)(p_stk) & 0xFFFFFFF8u);   /* align 8 bytes                            */

    p_stk -= 17u;                                  /* reserve the 68-byte (17-word) frame              */

    /* frame layout (word index == byte offset / 4):                                                   */
    p_stk[16] = (CPU_STK)p_task;                   /* 0x40  PC   = task entry                          */
    p_stk[15] = (CPU_STK)OS_CPU_PSR_Init;          /* 0x3C  PSR  = running PSR (EE+IE)                 */
    p_stk[14] = (CPU_STK)OS_CPU_TaskReturn;        /* 0x38  r15  = task-return trap                    */
    p_stk[13] = (CPU_STK)0x13131313u;              /* 0x34  r13                                        */
    p_stk[12] = (CPU_STK)0x12121212u;              /* 0x30  r12                                        */
    p_stk[11] = (CPU_STK)0x11111111u;              /* 0x2C  r11                                        */
    p_stk[10] = (CPU_STK)0x10101010u;              /* 0x28  r10                                        */
    p_stk[ 9] = (CPU_STK)0x09090909u;              /* 0x24  r9                                         */
    p_stk[ 8] = (CPU_STK)0x08080808u;              /* 0x20  r8                                         */
    p_stk[ 7] = (CPU_STK)0x07070707u;              /* 0x1C  r7                                         */
    p_stk[ 6] = (CPU_STK)0x06060606u;              /* 0x18  r6                                         */
    p_stk[ 5] = (CPU_STK)0x05050505u;              /* 0x14  r5                                         */
    p_stk[ 4] = (CPU_STK)0x04040404u;              /* 0x10  r4                                         */
    p_stk[ 3] = (CPU_STK)0x03030303u;              /* 0x0C  r3                                         */
    p_stk[ 2] = (CPU_STK)0x02020202u;              /* 0x08  r2                                         */
    p_stk[ 1] = (CPU_STK)0x01010101u;              /* 0x04  r1                                         */
    p_stk[ 0] = (CPU_STK)p_arg;                    /* 0x00  r0   = task argument                       */

    return (p_stk);
}

#ifdef __cplusplus
}
#endif
