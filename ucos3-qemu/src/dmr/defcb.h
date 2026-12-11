/*
*********************************************************************************************************
*   defcb -- a deferred-callback slot modeling the stock's weaponization sink (fn-ptr @0x3e174, arg
*   @0x3e178, drained by the event-flag task @0x03054b7c via 0x03032aa0: `if(*fn){ r0=*arg; jsr *fn;
*   *fn=0; }`). A background service task drains it. bug#2's arbitrary write overwrites the fn-ptr, so
*   the drain calls the attacker's target -- control-flow hijack from a pure memory write, no overflow.
*********************************************************************************************************
*/
#ifndef  DEFCB_H
#define  DEFCB_H

#include <os.h>

typedef struct {
    void       (*fn)(CPU_INT32U arg);   /* +0x00  the deferred callback (bug#2 target)                */
    CPU_INT32U   arg;                   /* +0x04                                                      */
} defcb_slot_t;

/* The stock drain @0x03032aa0 services TWO callback slots (pools 0x3032b68 and 0x3032b6c) in sequence,
 * under a lock, each {fn@0, arg@4}. Model both slots; slot[0] is the one the bug#2 demos target. */
typedef struct {
    defcb_slot_t  slot[2];
} defcb_t;

extern defcb_t  g_defcb;                /* the two slots (fixed global, like the stock 0x3e174 cluster) */

void  Defcb_Init (void);
void  Defcb_Drain(void);                /* lock; for each slot: if fn, call fn(arg) THEN clear (stock)  */
void  SvcTask    (void *p_arg);         /* background drain task (stock event-flag task)              */

#endif
