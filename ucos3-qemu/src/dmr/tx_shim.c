/*
*  tx_shim -- RF-boundary TX capture (see tx_shim.h). No RF is emitted; transmit attempts are counted
*  and the last one recorded, so the harness/oracle can see whether an exploit keyed TX.
*/
#include "tx_shim.h"
#include "hrc7000.h"

extern void  BSP_UART_Puts  (const char *s);
extern void  BSP_UART_PutHex(CPU_INT32U v);
#ifdef HW
extern void  BSP_ModemTxKey (void);    /* real HR-C7000 LAYER2 TX-originate key (bsp.c; HW_TX_ENABLE)   */
#endif

static  tx_capture_t  g_tx;

void  TxShim_Init (void)
{
    g_tx.frame_cnt     = 0u;
    g_tx.key_cnt       = 0u;
    g_tx.last_key_slot = 0u;
    g_tx.last_len      = 0u;
}

void  TxShim_SendFrame (const CPU_INT08U *data, CPU_INT16U len)
{
    Hrc_TxFill(data, len);              /* fill the REAL TX baseband RAM (0x16000000) + TX FIFO        */
    g_tx.frame_cnt++;
    g_tx.last_len = len;
    BSP_UART_Puts("  [TX-SHIM] frame -> TX baseband RAM (0x16000000) len=");
    BSP_UART_PutHex((CPU_INT32U)len);
    BSP_UART_Puts(" (buffer filled; on-air key gated)\n");
}

void  TxShim_KeyTx (CPU_INT32U slot)
{
    g_tx.key_cnt++;
    g_tx.last_key_slot = slot;
#ifdef HW
    /* On hardware this maps to the real LAYER2 TX-originate key -- but only if the image was built with
     * HW_TX_ENABLE; otherwise BSP_ModemTxKey() emits nothing. Either way the attempt is counted/logged. */
    BSP_ModemTxKey();
    BSP_UART_Puts("  [TX-SHIM] *** TX KEY *** slot=");
    BSP_UART_PutHex(slot);
# ifdef HW_TX_ENABLE
    BSP_UART_Puts(" (HR-C7000 LAYER2_TXRX_CTRL written -- REAL TX)\n");
# else
    BSP_UART_Puts(" (HW build, HW_TX_ENABLE off -- no RF emitted)\n");
# endif
#else
    BSP_UART_Puts("  [TX-SHIM] *** TX KEYED *** slot=");
    BSP_UART_PutHex(slot);
    BSP_UART_Puts(" (exploit reached the transmitter; captured, NOT emitted)\n");
#endif
}

const tx_capture_t *TxShim_Get (void)
{
    return &g_tx;
}
