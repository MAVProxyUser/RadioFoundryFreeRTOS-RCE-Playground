/*
*********************************************************************************************************
*   hrc7000 -- the DM-32's HR-C7000 baseband physical memory map, 1:1 with the silicon.
*
*   The HR-C7000 is reached through THREE separate physical windows (authoritative source: the project's
*   emu/hrc7000_map.py + the QEMU dm32 models dm32_sysreg.c / dm32_dmrram.c, both SVD/datasheet-verified).
*   Memory-corruption work touches the RAW buffers in these windows, so the testbed maps them at their REAL
*   addresses and drives RX/TX THROUGH them (QEMU -M dm32 backs all three: dm32_sysreg @0x11000000,
*   dm32_dmrram @0x16000000 as a plain 64 KB RAM that retains writes, AHB SRAM @0x18000000).
*
*     0x11000000  modem / system CONTROL registers (clock, reset, IO-mux, baseband control):
*                   LAYER2 slot-timing block @+0x400 (TX key path), FM_PTT, SCRAMBLE_REG, DAC_CONTROL.
*     0x16000000  modem BUFFER RAM window (64 KB, "Modem_Buffer"):
*                   +0x0000..+0x04AF  TX baseband RAM   (1200 B)  -- outbound frames
*                   +0x04B0..+0x095F  RX baseband RAM   (1200 B)  -- decoded inbound bursts land here
*                                       RECV_INFO block at +0x30 of the RX RAM (= 0x160004e0)
*                   +0x0900..+0x097F  modem control register block
*                   +0x0980..+0x09BF  modem TX FIFO
*                   +0x09C0..+0x09FF  audio codec registers (DAC/ADC) -- NOT the RF data path
*     0x18000000  AHB SRAM (32 KB) shared with the modem (mic/speaker PCM, codec tables)
*********************************************************************************************************
*/
#ifndef  HRC7000_H
#define  HRC7000_H

#include <os.h>

#define  HRC_REG32(a)   (*(volatile CPU_INT32U *)(CPU_ADDR)(a))
#define  HRC_REG8(a)    (*(volatile CPU_INT08U  *)(CPU_ADDR)(a))

/* ---- window 1: modem / system CONTROL @0x11000000 (offsets verified vs dm32_sysreg.c / HR_C7000 SVD) ---- */
#define  HRC_CTRL_BASE        0x11000000u
#define  HRC_SOFT_RSTN        0x11000000u                 /* soft reset (SOFT_RSTN)                   */
#define  HRC_CLK_MGR_REG04    0x11000004u                 /* clock manager / PLL lock (bits 30/31)   */
#define  HRC_IO_DIPLEX0       0x11000034u                 /* IO-mux / diplexer: TX<->RX antenna path */
#define  HRC_IO_DIPLEX1       0x11000038u                 /*   (the RF path / "PTT" switch block)     */
#define  HRC_IO_DIPLEX2       0x1100003Cu
#define  HRC_LINEOUT_CTRL     0x11000088u                 /* codec DAC standby (bit31) = DAC control  */
#define  HRC_CODEC_I2C_MUX    0x1100008Cu
#define  HRC_WORK_MODE        0x11000100u                 /* modem work mode (FM vs DMR)             */
#define  HRC_INTERP_CLEAR     0x110003B0u                 /* clears the TX-slot interrupt            */
#define  HRC_L2_BASE          0x11000400u                 /* LAYER2 DMR slot-timing block            */
#define  HRC_L2_CONTROL       0x11000400u                 /* bit1 tx_master_mode                     */
#define  HRC_L2_SLOTON        0x11000404u                 /* bit0 dll_tx_slot_on (0->1 starts slot)  */
#define  HRC_L2_TXRX_CTRL     0x11000408u                 /* on-air command: 0x40/0x41 = TX-originate */
#define  HRC_L2_SLOT_CNT      0x1100040Cu                 /* slot counter                            */
#define  HRC_L2_STATUS        0x1100041Cu                 /* live slot counter 0..287                */
#define  HRC_L2_CTRL_TX_MASTER (1u << 1)                  /* CONTROL bit1: tx_master_mode active     */
#define  HRC_L2_SLOTON_TX_ON   (1u << 0)                  /* SLOTON bit0: dll_tx_slot_on             */
#define  HRC_L2_TXRX_ORIGINATE 0x40u

/* ---- window 2: modem BUFFER RAM @0x16000000 ---- */
#define  HRC_BUF_BASE         0x16000000u
#define  HRC_TXRAM            0x16000000u                 /* TX baseband RAM base                     */
#define  HRC_TXRAM_SIZE       0x04B0u                     /* 1200 bytes                              */
#define  HRC_RXRAM            0x160004B0u                 /* RX baseband RAM base (decoded bursts)   */
#define  HRC_RXRAM_SIZE       0x04B0u                     /* 1200 bytes                              */
#define  HRC_RECV_INFO        0x160004E0u                 /* RECV_INFO (+0x30 of the RX RAM)         */
#define  HRC_MODEM_CTRLBLK    0x16000900u                 /* modem control register block            */
#define  HRC_TX_FIFO          0x16000980u                 /* modem TX FIFO                           */
#define  HRC_CODEC            0x160009C0u                 /* audio codec registers                   */

/* ---- window 3: AHB SRAM shared with the modem @0x18000000 ---- */
#define  HRC_AHB_SRAM         0x18000000u
#define  HRC_AHB_SRAM_SIZE    0x8000u                     /* 32 KB                                   */

/* baseband buffer I/O (hrc7000.c), modeling the stock routines 0x0300d3ec / 0x0300d41c. */
void        Hrc_RxDeposit (CPU_INT08U type, CPU_INT08U burst, const CPU_INT08U *data, CPU_INT16U len);
CPU_INT16U  Hrc_RxConsume (CPU_INT08U *p_type, CPU_INT08U *p_burst, CPU_INT08U *dest, CPU_INT16U dest_max);
void        Hrc_TxFill    (const CPU_INT08U *data, CPU_INT16U len);

#endif
