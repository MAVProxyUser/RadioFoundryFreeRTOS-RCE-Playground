/*
*  hrc7000 -- baseband buffer access routines, modeling the stock firmware's HR-C7000 buffer I/O so the
*  testbed drives decoded frames through the REAL memory-mapped RX/TX RAMs (0x16000000 window) instead of a
*  software ring. See hrc7000.h for the map.
*
*  Stock routines modeled:
*    - 0x0300d3ec  sram_16000000_block_write: byte-store loop INTO the baseband window (modem/firmware write)
*    - 0x0300d41c  copy N bytes FROM the RX baseband RAM (0x160004b0+off) to a destination (RX consume)
*  Both are plain byte copies; here they read/write the real window addresses, which QEMU -M dm32 backs with
*  dm32_dmrram (a 64 KB RAM that retains writes), so a modem-write -> firmware-read round-trips exactly.
*/
#include "hrc7000.h"

/* RECV_INFO header the modem leaves in the RX baseband RAM so the firmware knows the burst shape.
*  Laid at HRC_RECV_INFO (0x160004e0, = +0x30 of the RX RAM) -- the datasheet RECV_INFO location. */
typedef struct {
    CPU_INT08U  type;       /* +0x00  frame class (APRS short-data vs DMR LC burst)                    */
    CPU_INT08U  burst;      /* +0x01  DMR burst/frame type (7/8/10)                                    */
    CPU_INT16U  len;        /* +0x02  decoded payload length                                           */
} hrc_recv_info_t;

/* Modem side: deposit a decoded burst into the RX baseband RAM (0x160004b0) + its RECV_INFO (0x160004e0),
*  exactly where the HR-C7000 writes a received burst. (Models the modem's DMA into the RX RAM.) */
void  Hrc_RxDeposit (CPU_INT08U type, CPU_INT08U burst, const CPU_INT08U *data, CPU_INT16U len)
{
    volatile CPU_INT08U *rx  = (volatile CPU_INT08U *)(CPU_ADDR)HRC_RXRAM;
    volatile hrc_recv_info_t *ri = (volatile hrc_recv_info_t *)(CPU_ADDR)HRC_RECV_INFO;
    CPU_INT16U  i, n;

    n = (len > HRC_RXRAM_SIZE) ? HRC_RXRAM_SIZE : len;    /* RX RAM is 1200 bytes                     */
    for (i = 0u; i < n; i++) { rx[i] = data[i]; }         /* modem DMA into the RX baseband RAM       */
    ri->type  = type;
    ri->burst = burst;
    ri->len   = len;                                      /* the ATTACKER-controlled decoded length   */
}

/* Firmware side: read the RECV_INFO + copy the burst OUT of the RX baseband RAM into `dest`, modeling the
*  stock copy routine 0x0300d41c. Returns the decoded length (RECV_INFO.len) -- note it returns the staged
*  length, not a bound: this is the byte count that flows on into the parsers (the overflow source). */
CPU_INT16U  Hrc_RxConsume (CPU_INT08U *p_type, CPU_INT08U *p_burst, CPU_INT08U *dest, CPU_INT16U dest_max)
{
    const volatile CPU_INT08U *rx = (const volatile CPU_INT08U *)(CPU_ADDR)HRC_RXRAM;
    const volatile hrc_recv_info_t *ri = (const volatile hrc_recv_info_t *)(CPU_ADDR)HRC_RECV_INFO;
    CPU_INT16U  len, i, n;

    *p_type  = ri->type;
    *p_burst = ri->burst;
    len      = ri->len;
    n        = (len > dest_max) ? dest_max : len;         /* only the local copy buffer bounds this    */
    for (i = 0u; i < n; i++) { dest[i] = rx[i]; }         /* 0x0300d41c: byte copy from the RX RAM     */
    return len;                                           /* the unclamped decoded length flows on     */
}

/* TX side: write an outbound frame into the TX baseband RAM / TX FIFO before keying the slot (models the
*  stock TX buffer fill). The actual on-air key is BSP_ModemTxKey (LAYER2_TXRX_CTRL). */
void  Hrc_TxFill (const CPU_INT08U *data, CPU_INT16U len)
{
    volatile CPU_INT08U *tx = (volatile CPU_INT08U *)(CPU_ADDR)HRC_TXRAM;
    volatile CPU_INT32U *fifo = (volatile CPU_INT32U *)(CPU_ADDR)HRC_TX_FIFO;
    CPU_INT16U  i, n;

    n = (len > HRC_TXRAM_SIZE) ? HRC_TXRAM_SIZE : len;
    for (i = 0u; i < n; i++) { tx[i] = data[i]; }         /* fill the TX baseband RAM                 */
    *fifo = (CPU_INT32U)n;                                 /* kick the TX FIFO with the frame length   */
}
