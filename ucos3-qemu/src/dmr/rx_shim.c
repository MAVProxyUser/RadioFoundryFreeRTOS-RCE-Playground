/*
*  rx_shim -- RF-boundary RX, now 1:1 with the stock delivery path: decoded bursts travel through the REAL
*  HR-C7000 RX baseband RAM (0x160004b0) and the cds task blocks on OSFlagPend against the "event" flag
*  group -- exactly as the silicon does (verified dynamically: the cds task @0x0300e49c pends on the "FLAG"
*  object "event" @0x3a270, and reads the burst from the RX RAM via copy routine 0x0300d41c).
*
*  Flow (per burst, flow-controlled by task priority -- cds is higher-prio than the injector, so each burst
*  is consumed before the next, i.e. one burst in the RX RAM at a time, as on hardware):
*     inject: Hrc_RxDeposit -> RX baseband RAM (0x160004b0) + RECV_INFO (0x160004e0); OSFlagPost("event")
*     cds:    OSFlagPend("event", consume) -> Hrc_RxConsume (copy from 0x160004b0) -> parser
*/
#include "rx_shim.h"
#include "hrc7000.h"

#define  RX_FLAG_FRAME   0x0001u            /* "a decoded frame is in the RX RAM" event bit             */

/* The "event" flag group the cds task pends on (stock: OS_OBJ_TYPE_FLAG "event" @0x3a270). Pinned to the
*  stock RAM address by the linker section .stock_event (see bsp/dm32.ld). */
OS_FLAG_GRP  g_rx_evt __attribute__((section(".stock_event")));

static  rx_frame_t  g_frame;                /* the consumer's working frame (parser input buffer)       */

void  RxShim_Init (void)
{
    OS_ERR err;
    OSFlagCreate(&g_rx_evt, (CPU_CHAR *)"event", (OS_FLAGS)0, &err);
    (void)err;
}

/*
*  Producer/modem side: deposit a decoded burst into the RX baseband RAM and raise the "event" flag. On the
*  real radio the HR-C7000 DMAs the burst into the RX RAM and the modem ISR posts the flag; here the test
*  injector does the deposit and the post. cds (higher priority) preempts and consumes it immediately.
*/
int  RxShim_Inject (rx_type_t type, CPU_INT08U burst, const CPU_INT08U *data, CPU_INT16U len)
{
    OS_ERR err;

    if (len > RX_FRAME_MAX) {
        return 0;
    }
    Hrc_RxDeposit((CPU_INT08U)type, burst, data, len);            /* -> 0x160004b0 + RECV_INFO          */
    OSFlagPost(&g_rx_evt, (OS_FLAGS)RX_FLAG_FRAME, OS_OPT_POST_FLAG_SET, &err);
    (void)err;
    return 1;
}

/*
*  cds-task/consumer side: block on the "event" flag, then copy the burst OUT of the RX baseband RAM via the
*  modeled copy routine (0x0300d41c). Returns the parser input frame. Identical shape to the stock cds wake.
*/
rx_frame_t *RxShim_Pend (OS_ERR *p_err)
{
    CPU_INT08U  type, burst;
    CPU_INT16U  len;

    (void)OSFlagPend(&g_rx_evt, (OS_FLAGS)RX_FLAG_FRAME, 0u,
                     OS_OPT_PEND_FLAG_SET_ANY | OS_OPT_PEND_FLAG_CONSUME | OS_OPT_PEND_BLOCKING,
                     (CPU_TS *)0, p_err);
    if (*p_err != OS_ERR_NONE) {
        return (rx_frame_t *)0;
    }
    len = Hrc_RxConsume(&type, &burst, g_frame.data, RX_FRAME_MAX);   /* copy from 0x160004b0            */
    g_frame.type  = (rx_type_t)type;
    g_frame.burst = burst;
    g_frame.len   = len;                                               /* unclamped decoded length       */
    return &g_frame;
}
