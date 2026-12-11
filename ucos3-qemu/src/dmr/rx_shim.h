/*
*********************************************************************************************************
*   rx_shim -- the RF-boundary RX abstraction for the exploit harness.
*
*   The stock radio's receive chain is: RF -> HR-C7000 baseband -> DMR/APRS decode -> the `cds` data
*   task.  This shim replaces everything up to the decode output: a test "attacker" injects already-
*   decoded frames with RxShim_Inject(), and the cds task pulls them with RxShim_Pend() exactly as it
*   would pull decoded frames from the real modem driver.  The PARSER CODE IS UNCHANGED and cannot tell
*   it is in QEMU -- only this boundary differs.  On a real-radio port, RxShim_Pend() is backed by the
*   real modem driver instead of the injection ring; the cds task and the parsers do not change.
*
*   Frame types mirror the stock dispatch: APRS short-data records (-> bug#1 addAprsRecord) and DMR
*   voice/LC bursts (-> bug#2 reassembler).
*********************************************************************************************************
*/
#ifndef  RX_SHIM_H
#define  RX_SHIM_H

#include <os.h>

#define  RX_FRAME_MAX   300u            /* max decoded-frame payload (>= an oversized APRS record) */

typedef enum {
    RX_APRS    = 0,                     /* an APRS short-data record  -> aprs.c / addAprsRecord (bug#1) */
    RX_DMR_LC  = 1                      /* a DMR LC/voice burst frame -> reasm.c reassembler   (bug#2)  */
} rx_type_t;

typedef struct {
    rx_type_t   type;
    CPU_INT16U  len;                    /* payload length (attacker-controlled, up to RX_FRAME_MAX)   */
    CPU_INT08U  burst;                  /* DMR burst/frame type (7/8/10 for reasm; 0 for APRS)        */
    CPU_INT08U  data[RX_FRAME_MAX];
} rx_frame_t;

void        RxShim_Init  (void);                                           /* create the OS_SEM + ring */
int         RxShim_Inject(rx_type_t type, CPU_INT08U burst,
                          const CPU_INT08U *data, CPU_INT16U len);          /* attacker side: enqueue   */
rx_frame_t *RxShim_Pend  (OS_ERR *p_err);                                  /* cds task side: block+pop */

#endif
