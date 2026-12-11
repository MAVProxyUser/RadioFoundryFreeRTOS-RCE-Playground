/*
*  cds_task -- the DMR data task (see cds_task.h). Pends on the RX shim and dispatches, exactly as the
*  stock cds task consumes decoded modem frames. The parser code is unaware of the shim.
*/
#include "cds_task.h"
#include "rx_shim.h"
#include "aprs.h"

extern void  BSP_UART_Puts (const char *s);

reasm_t  g_cds_reasm __attribute__((section(".stock_reasm")));   /* pinned at the stock addr 0x3bfd4     */

/* live RX activity counters (for the LCD "it is receiving" indicators -- honest frame tallies) */
CPU_INT32U  g_cds_rx_frames;     /* total frames pulled from the RX path  */
CPU_INT32U  g_cds_aprs;          /* APRS short-data records received      */
CPU_INT32U  g_cds_dmr;           /* DMR reassembly fragments received     */
/* Reassembly sequence source: a real DMR packet's blocks all belong to ONE sequence, but the HR-C7000
 * delivers each block's raw payload whose leading byte varies, so keying new-seq off data[0] (the shim's
 * model) resets every block. For real OTA, force a CONSTANT per-packet seq so consecutive blocks ACCUMULATE
 * (the running-offset counter marches, as the stock does within one packet). 0xFFFFFFFF = use data[0]. */
CPU_INT32U  g_reasm_force_seq = 0u;   /* default 0: constant seq (pokeable; 0xFFFFFFFF = data[0]) */

void  CdsTask (void *p_arg)
{
    OS_ERR      err;
    rx_frame_t *f;

    (void)p_arg;
    Aprs_Init();
    Reasm_Init(&g_cds_reasm);
    BSP_UART_Puts("[cds] data task up: pending on RX shim\n");

    for (;;) {
        f = RxShim_Pend(&err);
        if ((f == (rx_frame_t *)0) || (err != OS_ERR_NONE)) {
            continue;
        }
        g_cds_rx_frames++;
        if (f->type == RX_APRS) {
            g_cds_aprs++;
            Aprs_Stage(f->data, f->len);     /* stage the received record (unclamped len)             */
            Aprs_Classify();                  /* -> addAprsRecord (bug#1 if oversized)                 */
        } else {                              /* RX_DMR_LC                                             */
            g_cds_dmr++;
            /* Drive bug#2 THROUGH the full reassembler state machine (new-seq detect, gate, path select,
             * OOB copy, bitmap, completion) -- not the bare accumulation call. seq is modeled from the
             * fragment's leading byte, as the stock derives it from the fragment. */
            CPU_INT08U seq = (g_reasm_force_seq <= 0xFFu)
                                 ? (CPU_INT08U)g_reasm_force_seq
                                 : ((f->len > 0u) ? f->data[0] : 0u);
            Reasm_Dispatch(&g_cds_reasm, f->burst, f->data, (CPU_INT08U)f->len, seq);
        }
    }
}
