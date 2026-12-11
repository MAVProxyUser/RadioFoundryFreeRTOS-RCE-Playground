/*
*  hmem -- the shared byte copy primitive (see hmem.h). Non-inlined on purpose: callers bsr here and
*  save r15 on their own frame, so an overflow through this reaches the caller's saved return address
*  (faithful to the stock, where addAprsRecord bsr's to memcpy @0x2b338). Built -O... but kept out of
*  line via its own translation unit + the noinline attribute.
*/
#include "hmem.h"

__attribute__((noinline))
void  hmemcpy (CPU_INT08U *dst, const CPU_INT08U *src, CPU_INT32U len)
{
    CPU_INT32U i;
    for (i = 0u; i < len; i++) {
        dst[i] = src[i];                /* exactly len bytes; no null-stop, no bound (stock 0x2b338) */
    }
}
