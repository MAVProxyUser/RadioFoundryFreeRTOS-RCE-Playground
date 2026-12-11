/*
*********************************************************************************************************
*   tx_shim -- the RF-boundary TX abstraction for the exploit harness.
*
*   The stock radio transmits by writing the HR-C7000 / LAYER2_TXRX_CTRL registers (e.g. 0x11000408 =
*   0x80 "transmit next slot") and handing frames to the modem.  This shim CAPTURES those actions
*   instead of keying a transmitter: a transmit attempt (including one an exploit triggers, like the
*   weaponized bug#2 -> TX key) is logged and counted so the harness can observe it without emitting RF.
*   On a real-radio port, these call the real modem driver; the parser/exploit code is identical.
*********************************************************************************************************
*/
#ifndef  TX_SHIM_H
#define  TX_SHIM_H

#include <os.h>

typedef struct {
    CPU_INT32U  frame_cnt;              /* # of TxShim_SendFrame calls   */
    CPU_INT32U  key_cnt;                /* # of TxShim_KeyTx calls       */
    CPU_INT32U  last_key_slot;          /* last slot argument            */
    CPU_INT16U  last_len;               /* last frame length             */
} tx_capture_t;

void               TxShim_Init     (void);
void               TxShim_SendFrame(const CPU_INT08U *data, CPU_INT16U len);  /* capture a TX frame */
void               TxShim_KeyTx    (CPU_INT32U slot);                          /* capture a TX key   */
const tx_capture_t *TxShim_Get     (void);                                     /* oracle: what TX'd  */

#endif
