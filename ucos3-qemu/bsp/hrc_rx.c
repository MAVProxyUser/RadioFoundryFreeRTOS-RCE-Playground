/*
*********************************************************************************************************
*   hrc_rx.c -- HR-C7000 baseband DMR RECEIVE (Stage 2 of real RX). Polled, no interrupts: put the chip in
*   DMR RX and poll SYS_INTERP_LIST for deframed bursts, then copy them out of RX RAM. Ported 1:1 from the
*   working Open25 driver (drivers/modem/hrc7000/hrc7000.c power_on_init + dmr_enter, hrc7000_dmr.c
*   chip_rx_restart + rx_burst + isr_sys). The data/LC RX path needs NO interrupt, OS tick, or codec.
*
*   Regs: 32-bit at 0x11000000 + off.  Buffers: bytes at 0x16000000 + off.
*   Burst-ready trigger: C7_SYS_INTERP_LIST(0x398) bit3 (SYS_DEFRAME). Burst status: C7_RX_TYPE_INFO(0x390).
*   Burst bytes: C7_RX_RAM (0x160004B0 + 0x00), 12/18/24 bytes by data_type.  HW build only.
*********************************************************************************************************
*/
#ifdef HW
#include <os.h>
#include "rx_shim.h"                     /* RxShim_Inject + rx_type_t: feed real bursts to the cds parser */

#define CB  0x11000000u                 /* control register base            */
#define BB  0x16000000u                 /* buffer RAM base                  */
#define C7RD(off)   (*(volatile CPU_INT32U *)(CPU_ADDR)(CB+(off)))
#define C7WR(off,v) do{ *(volatile CPU_INT32U *)(CPU_ADDR)(CB+(off)) = (CPU_INT32U)(v); }while(0)
#define BUF8(off)   (*(volatile CPU_INT08U *)(CPU_ADDR)(BB+(off)))

/* register offsets (verified vs Open25 hrc7000.h) */
#define WORK_MODE       0x100u
#define RF_MODE         0x104u
#define TX_IF_FREQ      0x10Cu
#define RF_CONTROL      0x110u
#define DEV_LIMITER     0x118u
#define THRESHOLD       0x120u
#define RX_IF_FREQ      0x1B0u
#define RF_RECV_DELAY   0x1B4u
#define LOCAL_CC        0x384u
#define VOICE_EMB_CTRL  0x388u
#define SCRAMBLE_REG    0x38Cu
#define RX_TYPE_INFO    0x390u
#define SYS_INT_LIST    0x398u
#define SYS_INT_MASK    0x39Cu
#define SYS_INT_CLEAR   0x3A0u
#define INTERP_CLEAR    0x3B0u
#define L2_CONTROL      0x400u
#define L2_SLOTON       0x404u
#define L2_TXRX         0x408u
#define L2_SLOT_PRE     0x424u
#define L2_BS_MODE      0x428u
#define BS_CACH         0x438u
#define FM_BANDWIDTH    0x500u
#define FM_DEV_COEF     0x504u
#define FM_PTT          0x560u
#define SYS_SOFT_RSTN   0x000u
#define REG_X06         0x168u
#define RX_RAM          0x4B0u          /* buffer offset */

#define WM_FM   0x80u
#define WM_DMR  0x6Eu
#define SYS_DEFRAME  (1u<<3)

/* analog front-end (the baseband's RX ADC digitizes the FD6818 IF) */
#define R32(a)        (*(volatile CPU_INT32U *)(CPU_ADDR)(a))
#define ADC_CTRL_REG  0x140D0000u          /* ADC controller +0x00                 */
#define DAC_PD_CTRL   0x140F0000u
#define DAC_PD_MODE   0x140F0004u
#define DAC_DATA_A    0x140F0008u
#define DAC_DATA_B    0x140F000Cu
#define DAC_DATA_C    0x140F0010u
#define IO_DIPLEX2    0x1100003Cu
#define DAC_C_INIT    0x06E2u
static void rx_us(CPU_INT32U us){ volatile CPU_INT32U i; while(us--){ for(i=0;i<60u;i++){ } } }

/* ---- observable state (peekable over dbglink) ---- */
CPU_INT32U  g_hrc_work_mode;            /* WORK_MODE readback (0x6E = DMR)          */
CPU_INT32U  g_rx_poll_calls;            /* Hrc_RxPoll invocations                   */
CPU_INT32U  g_rx_int_events;            /* times SYS_INTERP_LIST was non-zero       */
CPU_INT32U  g_rx_deframe;               /* SYS_DEFRAME (bit3) events                */
CPU_INT32U  g_rx_data_bursts;           /* deframed DATA bursts (sync_type==2, !voice) */
CPU_INT32U  g_rx_last_list;             /* last non-zero SYS_INTERP_LIST            */
CPU_INT32U  g_rx_last_rti;              /* last RX_TYPE_INFO                        */
CPU_INT32U  g_rx_last_dtype;            /* last data_type (bits 11:8)               */
CPU_INT32U  g_rx_last_len;              /* last burst payload length                */
CPU_INT08U  g_rx_last_payload[24];      /* last burst bytes from RX RAM+0           */
CPU_INT32U  g_rx_feed_cds = 1u;         /* 1 = feed real bursts to the cds parser (poke 0 to count only) */
CPU_INT32U  g_rx_fed;                   /* bursts fed to the cds parser             */
CPU_INT32U  g_rx_rearm;                 /* per-slot LAYER2_TXRX_CTRL re-arms (rx_tick) */

CPU_INT32U  g_clk_gate_before;          /* clock-gate reg (0x1100002C) as the loader left it */
CPU_INT32U  g_clk_gate_after;

void  Hrc_DmrInit (void)
{
    /* ---- enable the modem clock gates ----
     * The RFOUNDRY build inherits the Baofeng loader's clock and skips BSP_ClockInit (its PLL re-init +
     * lock-wait hung). But the loader gates only the clocks it needs (CPU/flash/UART); the HR-C7000 DMR DSP
     * gate is off, so the modem's registers accept writes (WORK_MODE reads back) yet its slot engine never
     * runs. The stock enables ALL gates via 0x1100002C=0xFFFFFFFF -- add ONLY that gate-enable (NO PLL
     * re-init, NO lock-wait), so the modem DSP gets a clock. */
    {
        volatile CPU_INT32U *clk = (volatile CPU_INT32U *)(CPU_ADDR)0x11000000u;
        g_clk_gate_before = clk[0x2Cu/4u];
        clk[0x24u/4u] |= 0x02u;                 /* +0x24 enable (captured from stock) */
        clk[0x2Cu/4u]  = 0xFFFFFFFFu;           /* enable all clock gates (writable bits already on: 0x00FF07FF) */
        g_clk_gate_after = clk[0x2Cu/4u];
        /* NOTE: +0x28 upper bits (0x00070000) and the +0x04/+0x10 PLL config are NOT writable on top of the
         * Baofeng loader's clock (verified: writes don't stick / the PLL lock-wait hangs). So the modem clock
         * cannot be reconfigured from here; the loader's clock is what we have. The demod-idle blocker is NOT
         * the clock gate (register access works; DMO slot counter is signal-driven). */
    }

    /* ---- analog front-end (hrc_modem_analog_init): the RX ADC digitizes the FD6818 IF ---- */
    R32(ADC_CTRL_REG) = (1u<<3); rx_us(2u); R32(ADC_CTRL_REG) = 0u;   /* ADC controller reset + idle */
    R32(IO_DIPLEX2) &= ~(1u<<28);                                     /* DAC B to its pin            */
    R32(DAC_PD_CTRL) = 0x01u;                                         /* DAC A off, B/C on           */
    R32(DAC_PD_MODE) = 0x01u;
    R32(DAC_DATA_A) = 0u; R32(DAC_DATA_B) = 0u; R32(DAC_DATA_C) = DAC_C_INIT;

    /* ---- power-on (hrc7000_power_on_init): codec clock chain + RX ADC ---- */
    C7WR(FM_BANDWIDTH, 0x5Fu);
    C7WR(FM_DEV_COEF,  0x33500u);
    /* internal audio codec: reset pulse, then its set-up. CR_CK clocks the modem's sample path, so the
     * DMR RX DSP stays idle without this. Codec regs are byte-mapped at BUF 0x9C0 + reg. */
    C7WR(SYS_SOFT_RSTN, C7RD(SYS_SOFT_RSTN) & ~0x10u);   /* assert codec reset */
    rx_us(3u);
#define CWR(reg,v)  do{ BUF8(0x9C0u + (reg)) = (CPU_INT08U)(v); }while(0)
    CWR(0x08u,0xC0u); CWR(0x09u,0xC0u);                 /* AICR_DAC/ADC   */
    CWR(0x0Bu,0x00u); CWR(0x0Cu,0x70u);                 /* CR_MIC1/2      */
    CWR(0x0Du,0x20u); CWR(0x0Fu,0x20u);                 /* CR_DAC/ADC     */
    CWR(0x12u,0x0Cu); CWR(0x13u,0x40u);                 /* CR_VIC, CR_CK  */
    CWR(0x1Fu,0x80u); CWR(0x23u,0x00u); CWR(0x25u,0x8Bu); /* GCR_DACL/MIC1/ADCL */
    CWR(0x2Bu,0x00u); CWR(0x2Fu,0x00u); CWR(0x30u,0x34u); /* CR_DAC_AGC/ADC_AGC/DR_ADC_AGC */
    C7WR(0x088u, 0x01u);                                /* C7_LINEOUT_CTRL */
    C7WR(RF_MODE,      0x03268860u);    /* RF_MODE_VALUE with bit12 cleared (any-CC) */
    C7WR(DEV_LIMITER,  0x0000FF00u);
    C7WR(SYS_SOFT_RSTN,0x190u);          /* release codec reset + enable blocks */
    C7WR(0x070u, 0x8000001Bu);          /* C7_DAC_CONTROL                              */
    C7WR(0x074u, C7RD(0x074u) | 0x41C3u);  /* C7_ADC_CONTROL: enable the RX digitizer  */
    C7WR(0x080u, 0x02u);                /* C7_AUDIO_CONTROL = I2S_SLAVE */
    C7WR(0x084u, 0x03u);                /* C7_AUDIO_BUFFER_CLR */
    C7WR(RF_CONTROL,   0x0000001Au | (4u<<16) | (31u<<8));   /* tx-lead/pre-on defaults */
    /* send sync words */
    C7WR(0x12Cu,0xD5D7F7u); C7WR(0x130u,0x7FD757u); C7WR(0x134u,0x77D55Fu); C7WR(0x138u,0x7DFD77u);
    /* recv sync words */
    C7WR(0x13Cu,0xD5D7F7u); C7WR(0x140u,0x7FD757u);   /* MS   */
    C7WR(0x144u,0xDFF57Du); C7WR(0x148u,0x75DF5Du);   /* BS   */
    C7WR(0x14Cu,0xF7FDD5u); C7WR(0x150u,0xDDFD55u);   /* TDMA1*/
    C7WR(0x154u,0xD7557Fu); C7WR(0x158u,0x5FF7F5u);   /* TDMA2*/
    C7WR(0x15Cu,0x77D55Fu); C7WR(0x160u,0x7DFD77u);   /* RC   */
    C7WR(THRESHOLD, 0x0978786Fu);
    C7WR(0x350u,0x6969u);               /* PI_CRC_MASK  */
    C7WR(0x354u,0x969696u);             /* RS_H_MASK    */
    C7WR(0x358u,0u);                    /* RS_H_INIT    */
    C7WR(0x35Cu,0x999999u);             /* RS_T_MASK    */
    C7WR(0x360u,0u);                    /* RS_T_INIT    */
    C7WR(0x364u,0xA5A5u);               /* CSBK_CRC_MASK*/
    C7WR(0x368u,0xAAAAu);               /* MBCH_CRC_MASK*/
    C7WR(0x36Cu,0xCCCCu);               /* DATAH_CRC_MASK*/
    C7WR(0x370u,0xF0u); C7WR(0x374u,0x1FFu); C7WR(0x378u,0x10Fu); C7WR(0x37Cu,0u);  /* undocumented */
    C7WR(0x380u,0u);                    /* CRC8_INIT    */
    C7WR(VOICE_EMB_CTRL,0u);
    C7WR(SCRAMBLE_REG,0u);
    C7WR(SYS_INT_MASK, 0x1187Fu);       /* SYS_INT_ENABLE: deframe/late-LC/short-LC/l2 points visible */
    C7WR(L2_SLOT_PRE, 0x551010u);
    C7WR(L2_BS_MODE,  0x900u);          /* reset BS mode */
    C7WR(BS_CACH,     0u);
    C7WR(REG_X06,     0x14u);
    C7WR(RF_RECV_DELAY,0x36B0u);
    C7WR(RX_IF_FREQ,  0x0BB800u);
    C7WR(TX_IF_FREQ,  0x0BB800u);
    /* enable RECV sync detection (bit31 on each H word) */
    C7WR(0x13Cu, C7RD(0x13Cu)|0x80000000u);
    C7WR(0x144u, C7RD(0x144u)|0x80000000u);
    C7WR(0x14Cu, C7RD(0x14Cu)|0x80000000u);
    C7WR(0x154u, C7RD(0x154u)|0x80000000u);
    C7WR(WORK_MODE, WM_FM);

    /* ---- enter DMR (hrc7000_dmr_enter) ---- */
    C7WR(FM_PTT, 0u);
    C7WR(WORK_MODE, WM_FM);
    C7WR(WORK_MODE, WM_DMR);

    /* ---- receiver start (chip_rx_restart), DMO/passive, any color code ---- */
    C7WR(LOCAL_CC, 0x100u);             /* cc_opt1: deframe any CC */
    C7WR(INTERP_CLEAR, 0x07u);
    C7WR(SYS_INT_CLEAR, C7RD(SYS_INT_LIST));
    C7WR(WORK_MODE, WM_FM);
    C7WR(WORK_MODE, WM_DMR);
    C7WR(VOICE_EMB_CTRL, 0x02u);
    C7WR(L2_CONTROL, 0xC0u);            /* L2_PASSIVE (DMO) */
    C7WR(L2_SLOTON,  0x00u);
    C7WR(L2_TXRX,    0xC00000u);        /* release RX/TX slot sync */
    C7WR(L2_TXRX,    0x40u);            /* TXRX_RX: receive every slot */
    C7WR(L2_SLOTON,  0x05u);            /* SLOTON_RXTX */

    /* ---- route the FD6818 IF INTO the HR-C7000 ADC (the missing piece) ----
     * PIN_SPK_SOURCE = PTB15 (pin 0x2F): 1 = FD6818 audio to the speaker (and OFF the HR-C7000 ADC), so
     * DMR receive finds NO sync while it is high; 0 = into the HR-C7000 for DMR RX. PIN_MIC_PATH = PTB14
     * (0x2E) is its complement. (radio_dm32.c speaker_source, pins.h.) GPIOB base 0x14100000, bits 15/14. */
    R32(0x14100000u + 0x04u) |= (1u<<15) | (1u<<14);   /* DDR: PTB15, PTB14 outputs */
    R32(0x14100000u + 0x00u) &= ~(1u<<15);             /* PTB15 = 0 -> FD6818 IF into the HR-C7000 ADC */
    R32(0x14100000u + 0x00u) |=  (1u<<14);             /* PTB14 = 1 (complement) */

    g_hrc_work_mode = C7RD(WORK_MODE);
}

/* Polled RX: drain SYS_INTERP_LIST; on a deframed DATA burst, capture it. Safe to call from a task/idle
 * loop (this is hrc7000_dmr_isr_sys's logic without interrupt context). Fast: a few reads + <=24-byte copy. */
void  Hrc_RxPoll (void)
{
    int loops;
    g_rx_poll_calls++;
    for (loops = 0; loops < 4; loops++) {
        CPU_INT32U list = C7RD(SYS_INT_LIST);
        if (list == 0u) { break; }
        C7WR(SYS_INT_CLEAR, list);              /* clear what we read */
        g_rx_int_events++;
        g_rx_last_list = list;
        /* Per-slot RX re-arm (reference rx_tick, hrc7000_dmr.c:736): on a layer-2 timeslot tick
         * (SYS_INTERP_LIST bits 0/1 = dll_rdy_interp_tx/rx) re-write LAYER2_TXRX_CTRL=TXRX_RX, or the
         * chip receives only the first slot's burst then goes idle. This is why a long confirmed-data
         * packet deframed ~1 block here but 62 on RadioFoundry (which re-arms every slot). */
        if (list & 0x3u) { C7WR(L2_TXRX, 0x40u); g_rx_rearm++; }
        if (list & SYS_DEFRAME) {
            CPU_INT32U rti = C7RD(RX_TYPE_INFO);
            CPU_INT08U sync_type = (CPU_INT08U)(rti & 3u);
            CPU_INT08U dtype     = (CPU_INT08U)((rti >> 8) & 0xFu);
            int        voice     = (((rti >> 12) & 7u) >= 1u);
            g_rx_deframe++;
            g_rx_last_rti = rti; g_rx_last_dtype = dtype;
            if (!voice && sync_type == 2u) {    /* a DMR DATA/LC burst */
                CPU_INT16U len = (dtype == 0x8u) ? 18u : (dtype == 0xAu) ? 24u : 12u;
                CPU_INT16U i;
                for (i = 0u; i < len; i++) { g_rx_last_payload[i] = BUF8(RX_RAM + i); }
                g_rx_last_len = len;
                g_rx_data_bursts++;
                /* Feed the REAL off-air burst into the cds parser path (bug#2 reassembler / bug#1 APRS),
                 * exactly as the host-inject shim does -- now driven by genuine received DMR. */
                if (g_rx_feed_cds) {
                    RxShim_Inject(RX_DMR_LC, dtype, g_rx_last_payload, len);
                    g_rx_fed++;
                }
            }
        }
    }
}
#endif /* HW */
