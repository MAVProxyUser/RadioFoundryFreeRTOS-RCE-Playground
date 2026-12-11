/*
*  defcb -- deferred-callback slot + drain task (see defcb.h). The drain is the control-flow sink bug#2
*  hijacks: a background task periodically runs Defcb_Drain(), which calls whatever fn-ptr the slot
*  holds. Normally firmware sets it; here, bug#2's arbitrary write sets it to the attacker's target.
*/
#include "defcb.h"

extern void  BSP_UART_Puts (const char *s);

defcb_t  g_defcb __attribute__((section(".stock_defcb")));   /* pinned at the stock sink addr 0x3e174   */

void  Defcb_Init (void)
{
    CPU_INT32U s;
    for (s = 0u; s < 2u; s++) {
        g_defcb.slot[s].fn  = (void (*)(CPU_INT32U))0;
        g_defcb.slot[s].arg = 0u;
    }
}

/*
*  Drain exactly like the stock @0x03032aa0: take the lock, then for EACH of the two slots, if the fn-ptr
*  is non-null, load the arg, call it, and clear it AFTER the call (the stock order: jsr *fn; *fn=0), then
*  release the lock. A legitimate deferred job runs once; a bug#2-corrupted fn-ptr runs the attacker's code.
*  The lock is modeled with the scheduler lock (held across the callbacks, as the stock holds its lock
*  across the jsr), rather than disabling interrupts, so the tick keeps running.
*/
void  Defcb_Drain (void)
{
    OS_ERR      err;
    CPU_INT32U  s;

    OSSchedLock(&err);                              /* stock bsr lock-enter @0x3032aa6                 */
    for (s = 0u; s < 2u; s++) {
        void (*fn)(CPU_INT32U) = g_defcb.slot[s].fn;
        CPU_INT32U arg         = g_defcb.slot[s].arg;
        if (fn != (void (*)(CPU_INT32U))0) {
            fn(arg);                                /* <-- jsr *fn : control-flow sink                 */
            g_defcb.slot[s].fn = (void (*)(CPU_INT32U))0;   /* clear AFTER the call (stock order)      */
        }
    }
    OSSchedUnlock(&err);                            /* stock bsr lock-exit @0x3032ad0                  */
}

void  SvcTask (void *p_arg)
{
    OS_ERR err;
    (void)p_arg;
    BSP_UART_Puts("[svc] deferred-callback drain task up\n");
    for (;;) {
        Defcb_Drain();
        OSTimeDly(10u, OS_OPT_TIME_DLY, &err);
    }
}
