/*
*  Board support for the CK803S / QEMU -M dm32 uC/OS-III playground.
*
*  UART0  @ 0x14030000 (csky_uart): THR @+0x00, LSR @+0x14.  csky_uart runs in FIFO mode where
*         THRE (bit5) polarity is inverted, so TX-ready is polled on TEMT (bit6).
*  Timer  @ 0x14000000 (DW APB, 6 ch, 0x14 stride): LoadCount+0, Ctrl+8 (en|mode|mask), EOI+0xc.
*         Channel 0 -> PIC source 1 -> CPU vector 33.  Clock = 84 MHz.
*  PIC    @ 0x17000000: MASK@0x08 (1=masked, reset all-masked), VECTOR@0x0c (CPU vec = src + vec0).
*/

#include <os.h>                 /* OSTimeTick, OS_CPU_ISR_FNCT / OS_CPU_ISR_Table (common dispatcher) */
#include "bsp.h"

typedef unsigned int   u32;
typedef unsigned char  u8;

#define REG32(a)   (*(volatile u32 *)(a))

/* ---- UART0 ---- */
#define UART0_BASE   0x14030000u
#define UART_THR     REG32(UART0_BASE + 0x00u)   /* write: TX holding; read: RX buffer (RBR)           */
#define UART_RBR     REG32(UART0_BASE + 0x00u)
#define UART_LSR     REG32(UART0_BASE + 0x14u)
#define LSR_TEMT     0x40u
#define LSR_DR       0x01u                         /* receiver has a byte                               */

/* ---- DW APB timer, channel 0 ---- */
#define TMR_BASE     0x14000000u
#define TMR_CH0_LOAD REG32(TMR_BASE + 0x00u)
#define TMR_CH0_CTRL REG32(TMR_BASE + 0x08u)
#define TMR_CH0_EOI  REG32(TMR_BASE + 0x0Cu)
#define TMR_CTRL_ENABLE  0x1u
#define TMR_CTRL_MODE    0x2u     /* 1 = periodic / user-defined reload */
#define TMR_CTRL_MASK    0x4u     /* 1 = interrupt masked */
#define TMR_APB_HZ   84000000u

/* ---- PIC ---- */
#define PIC_BASE     0x17000000u
#define PIC_MASK     REG32(PIC_BASE + 0x08u)   /* bit=1 masked */
#define PIC_VECTOR   REG32(PIC_BASE + 0x0Cu)   /* CPU vector = source + vector0[6:0] */
#define PIC_COW1     REG32(PIC_BASE + 0x10u)   /* write-only: eoi[2], feoi[3] */
#define PIC_COW1_EOI 0x4u                       /* end the one source in service */

#ifdef HW
/* ============================ real-hardware-only BSP init =============================
*  Clock/PLL and SPI-flash XIP are NOT configured here: the RE of the stock image
*  (GD25080ETIG.BIN) shows the firmware never programs them -- only 4 scattered writes to the
*  0x11000xxx system/modem region, none early, and the 0x04000000 SSI writes are all in the
*  high-address runtime codeplug driver, not XIP setup. The CK803S boot ROM sets up SPI XIP and
*  the base clock before jumping to the flash entry (0x03001000); our image, entered the same way
*  via the same DH_FLAG header, inherits that identical state -- exactly as the stock firmware does.
*  So this init only covers what the stock firmware ITSELF does early: the debug UART baud and the
*  boot GPIO (power-hold). See PORT_TO_HARDWARE.md. */

/* GPIO bank B @0x14100000 (dm32 map): DR @+0x00, DDR @+0x04 (1=output). */
#define GPIOB_BASE   0x14100000u
#define GPIOB_DR     REG32(GPIOB_BASE + 0x00u)
#define GPIOB_DDR    REG32(GPIOB_BASE + 0x04u)

/* DW apb UART0 baud latch (same core already driven for TX/RX): DLL@+0x00, DLH@+0x04 (when DLAB=1),
*  FCR@+0x08 (write), LCR@+0x0C (DLAB=bit7). */
#define UART_DLL     REG32(UART0_BASE + 0x00u)
#define UART_DLH     REG32(UART0_BASE + 0x04u)
#define UART_FCR     REG32(UART0_BASE + 0x08u)
#define UART_LCR     REG32(UART0_BASE + 0x0Cu)

/* Our firmware owns its debug UART, so we PICK the baud (host dbglink.py --baud must match) rather
*  than chase the stock's (its divisor lives inside a base+offset driver, not a catchable literal).
*  BSP_PCLK_HZ is the UART peripheral clock: the timer APB is 84 MHz; if the UART PCLK differs on
*  silicon, adjust this one constant (confirmable by scoping the line or reading the DLL/DLH latch
*  over the debuglink). */
#define BSP_PCLK_HZ  84000000u
#define BSP_BAUD     115200u
#define BSP_DIVISOR  ((BSP_PCLK_HZ + (8u * BSP_BAUD)) / (16u * BSP_BAUD))   /* rounded */

void  BSP_HwInit (void)
{
    u32 div = BSP_DIVISOR;

#ifndef RFOUNDRY
    /* Cold boot (full-flash): program the PLL ourselves. Behind the Baofeng bootloader (RFOUNDRY build) the
     * loader already started the PLL and the app must INHERIT it -- Open25's system.c does
     * hrc_clock_restore_loader() and never re-inits the PLL; re-touching it here hangs the lock-wait. So the
     * bootloader-flashed image skips this and runs on the loader's 84 MHz clock (UART divisor 46 is correct). */
    BSP_ClockInit();
#endif

    /* --- debug UART0 baud (8N1, FIFOs), BUSY-SAFE (Open25 uart_format.h / gotchas.md 2.8) ---
     * The DesignWare apb UART IGNORES a line-control or divisor write while it is receiving or holds a
     * received character. The loader talks to the host UART at boot, so at hand-off it may still be busy:
     * a plain LCR/DLL/DLH write is then DROPPED, the divisor stays whatever it was, and the DLL/DLH writes
     * (DLAB not actually set) land in THR/IER -> the link stays DEAF until a power cycle. So: drain RX,
     * write LCR=DLAB and READ IT BACK (retry if dropped), write + verify the divisor, then 8N1 + FIFOs. */
    {
#define UFMT(off)  REG32(UART0_BASE + (off))
        u32 lo = div & 0xFFu, hi = (div >> 8) & 0xFFu;
        u32 n, i;
        UFMT(0x04u) = 0u;                                /* IER = 0                                       */
        for (n = 1u; n <= 100000u; n++) {
            for (i = 0u; (i < 64u) && ((UFMT(0x14u) & 0x01u) != 0u); i++) { (void)UFMT(0x00u); }  /* drain RX */
            UFMT(0x0Cu) = 0x80u;                         /* LCR = DLAB                                    */
            if ((UFMT(0x0Cu) & 0xFFu) != 0x80u) { continue; }   /* dropped (busy) -> retry               */
            UFMT(0x00u) = lo;                            /* DLL                                           */
            UFMT(0x04u) = hi;                            /* DLH                                           */
            if (((UFMT(0x00u) & 0xFFu) == lo) && ((UFMT(0x04u) & 0xFFu) == hi)) {
                UFMT(0x0Cu) = 0x03u;                     /* LCR = 8N1 (clears DLAB)                        */
                if ((UFMT(0x0Cu) & 0xFFu) == 0x03u) { UFMT(0x08u) = 0x67u; break; }  /* FCR: FIFOs on+reset */
            }
        }
        UFMT(0x08u) = 0x67u;                             /* FIFOs on regardless                           */
#undef UFMT
    }

    /* --- boot GPIO / power-hold --- replicates the observed stock boot (dynamic GPIO trace): the
     * FIRST outputs driven are bank-B bits 0,1 (pins 32,33), driven LOW. Keeping the radio powered
     * depends on this; the active-low polarity is NOT yet confirmed, so verify before trusting on
     * hardware (wrong polarity could drop power). Recovery pins 43/51 (bank-B bits 11,19) are LEFT
     * as inputs so the boot ROM can still read them for recovery. */
    GPIOB_DDR |= 0x3u;                   /* bits 0,1 -> output                                       */
    GPIOB_DR  &= ~0x3u;                  /* drive low (matches observed boot)                        */
}

/* ================= HR-C7000 modem (reversed from the stock + the SVD-verified QEMU model) =============
*  sysreg/modem base @0x11000000 (the stock builds it as `movi r3,0x88; lsli r3,r3,21`, which is why no
*  literal pool points at it). LAYER2 slot-timing block @+0x400. Register map (HR_C7000-DM32.svd, verified
*  against dm32_sysreg.c and the stock firmware):
*     +0x400 LAYER2_CONTROL   bit1 tx_master_mode (1 = active, free-running establishment)
*     +0x404 LAYER2_SLOTON    bit0 dll_tx_slot_on (0->1 transition starts the TX slot counter)
*     +0x408 LAYER2_TXRX_CTRL on-air command; the stock writes 0x40/0x41 while a TX slot is established
*                             = TX-ORIGINATE (the observable "it transmitted")
*     +0x40c LAYER2_SLOT_CNT / +0x41c LAYER2_STATUS  live 0..287 slot counter
*  A 30 ms slot timer wraps 287->0 and raises the TX-slot interrupt on PIC source 30; the stock ISR
*  @0x2c42c reads STATUS and clears it via the INTERP (clear_time_txslot_inter) bit. */
#define MODEM_BASE     0x11000000u
#define L2_CONTROL     REG32(MODEM_BASE + 0x400u)
#define L2_SLOTON      REG32(MODEM_BASE + 0x404u)
#define L2_TXRX_CTRL   REG32(MODEM_BASE + 0x408u)
#define L2_STATUS      REG32(MODEM_BASE + 0x41Cu)
#define L2_TXRX_ORIGINATE 0x40u
/* wider modem control (offsets verified vs dm32_sysreg.c): */
#define WORK_MODE      REG32(MODEM_BASE + 0x100u)   /* modem work mode (FM vs DMR)                       */
#define INTERP_CLEAR   REG32(MODEM_BASE + 0x3B0u)   /* clears the TX-slot interrupt                      */
#define IO_DIPLEX0     REG32(MODEM_BASE + 0x034u)   /* IO-mux / diplexer: TX<->RX antenna path ("PTT")   */
#define L2_CTRL_TX_MASTER  (1u << 1)                /* CONTROL bit1: tx_master_mode                      */
#define L2_SLOTON_TX_ON    (1u << 0)                /* SLOTON bit0:  dll_tx_slot_on                      */
#define WORK_MODE_DMR  0x1u                          /* DMR work mode (vs FM)                            */

/* The FULL TX-originate sequence the stock performs to key a DMR slot, mapped to the real registers:
*    1) select DMR work mode, 2) set the diplexer to TX, 3) CONTROL.tx_master = 1 (establish), 4) SLOTON
*    0->1 (arm the slot), 5) write TXRX_CTRL = 0x40 (ON-AIR originate), 6) clear the TX-slot interrupt.
*  ALL of it is gated behind HW_TX_ENABLE (default OFF): a non-HW_TX build captures the attempt and emits
*  nothing. On silicon only the HW_TX_ENABLE build drives these registers. */
void  BSP_ModemTxKey (void)
{
#ifdef HW_TX_ENABLE
    WORK_MODE    = WORK_MODE_DMR;                    /* 1) DMR mode                                      */
    IO_DIPLEX0  |= 0x1u;                             /* 2) diplexer -> TX path (RF "PTT")                */
    L2_CONTROL  |= L2_CTRL_TX_MASTER;                /* 3) establish tx_master                           */
    L2_SLOTON   &= ~L2_SLOTON_TX_ON;                 /* 4) SLOTON 0 -> 1 (rising edge arms the slot)     */
    L2_SLOTON   |=  L2_SLOTON_TX_ON;
    L2_TXRX_CTRL = L2_TXRX_ORIGINATE;                /* 5) ON-AIR originate (the only RF-emitting write) */
    INTERP_CLEAR = 1u;                               /* 6) clear the TX-slot interrupt (stock ISR 0x2c42c)*/
#endif
    /* HW_TX_ENABLE off: emit nothing; the shim still counts the attempt.                              */
}

/* ---- firmware clock/PLL init -- the EXACT sequence the stock runs at IRAM 0x12480, captured live from the
*  stock on QEMU -M dm32 by single-stepping and logging every clock-manager write (no longer guessed). The
*  two masks that previously needed a clean decode are the captured values 0x11000010=0x40712 and the
*  0x11000004 config OR 0x3. Programs the PLL and busy-waits for lock, then enables the clock gates. */
#define CLKMGR_BASE    0x11000000u
#define CLK_LOCK_BIT   (1u << 30)                /* 0x11000004 bit30 = PLL locked                        */
static void bsp_clk_delay (u32 n) { volatile u32 i; for (i = 0u; i < n; i++) { } }
void  BSP_ClockInit (void)
{
    volatile u32 *c = (volatile u32 *)(CPU_ADDR)CLKMGR_BASE;
    c[0x30u/4u] = 0x00000004u;                   /* +0x30 = 4                                            */
    c[0x10u/4u] = (c[0x10u/4u] & 0xFF000000u) | 0x00040712u;   /* +0x10 PLL config (captured)            */
    c[0x28u/4u] = 0x00070006u;                   /* +0x28 (captured)                                     */
    c[0x24u/4u] |= 0x00000002u;                  /* +0x24 bseti bit1 (enable)                            */
    c[0x04u/4u] |= 0x00000003u;                  /* +0x04 config bits 0,1 (captured: 0xc0000000->..0003) */
    while ((c[0x04u/4u] & CLK_LOCK_BIT) == 0u) { }            /* busy-wait PLL lock (bit30)               */
    c[0x04u/4u] &= ~0x00000004u; bsp_clk_delay(100u);         /* clear bit2                                */
    c[0x04u/4u] &= ~0x00000008u; bsp_clk_delay(100u);         /* clear bit3                                */
    c[0x2cu/4u] = 0xFFFFFFFFu;                   /* +0x2c clock-gate enable-all                          */
    c[0x3cu/4u] &= ~0x00000003u;                 /* +0x3c clear bits 0,1                                 */
}
#endif /* HW */

/*
*  Initial task PSR (EE+IE), captured by bsp/startup.S from the running supervisor PSR.
*  Defined here so os_cpu_c.c (OSTaskStkInit) and startup.S share one storage word.
*/
u32  OS_CPU_PSR_Init = 0u;

/* ---------------------------------------------------------------- UART ---- */
void  BSP_UART_Putc (char c)
{
    u32 spin = 200000u;                  /* bounded like Open25's TX_SPIN: a stalled UART gives up, never hangs */
    while (((UART_LSR & LSR_TEMT) == 0u) && (--spin != 0u)) { }
    UART_THR = (u32)(u8)c;
}

void  BSP_UART_Puts (const char *s)
{
    while (*s) {
        if (*s == '\n') {
            BSP_UART_Putc('\r');
        }
        BSP_UART_Putc(*s++);
    }
}

void  BSP_UART_PutHex (u32 v)
{
    static const char hex[] = "0123456789abcdef";
    int i;
    BSP_UART_Putc('0'); BSP_UART_Putc('x');
    for (i = 28; i >= 0; i -= 4) {
        BSP_UART_Putc(hex[(v >> i) & 0xFu]);
    }
}

/* ---- UART RX (polled); backs the debuglink command channel ---- */
int  BSP_UART_RxReady (void)
{
    return (UART_LSR & LSR_DR) != 0u;
}

/* Optional idle hook, called while BSP_UART_Getc waits for a byte. Used to poll the HR-C7000 for
 * received DMR bursts continuously (no interrupts) without missing serial RX -- the hook must be FAST. */
void (*g_uart_idle_hook)(void) = (void (*)(void))0;

/* Blocking read of one byte (polled). The debuglink task calls this from task context. */
int  BSP_UART_Getc (void)
{
    while ((UART_LSR & LSR_DR) == 0u) {
        if (g_uart_idle_hook != (void (*)(void))0) { g_uart_idle_hook(); }
    }
    return (int)(UART_RBR & 0xFFu);
}

/* ---- crash record (populated by BSP_FaultReport so the debuglink can report it) ---- */
BSP_CRASH  g_crash = { 0u, 0u, 0u, 0u };

/* ---- crash-capture oracle (called from bsp/fault.S on any CPU fault) ---- */
void  BSP_FaultReport (u32 epc, u32 epsr, u32 vec)
{
    g_crash.valid = 1u;                 /* record BEFORE the faithful spin, for the debuglink / tooling */
    g_crash.vec   = vec;
    g_crash.epc   = epc;
    g_crash.epsr  = epsr;
    BSP_UART_Puts("\n########## CPU FAULT (crash-capture oracle) ##########\n");
    BSP_UART_Puts("  vec=");   BSP_UART_PutHex(vec);
    BSP_UART_Puts("  (1=misalign 2=access 3=divz 4=illegal 5=priv)\n");
    BSP_UART_Puts("  EPC=");   BSP_UART_PutHex(epc);
    BSP_UART_Puts("  <- faulting PC = the value that landed on the saved return address\n");
    BSP_UART_Puts("  EPSR=");  BSP_UART_PutHex(epsr);
    BSP_UART_Puts("\n  If EPC matches the injected overflow bytes, the exploit CONTROLS PC.\n");
    BSP_UART_Puts("  (stock behavior from here: br . spin, interrupts off -> the hard lock.)\n");
    BSP_UART_Puts("######################################################\n");
}

/* ------------------------------------------ software interrupt vector table ---- */
/*
*  OS_CPU_IntDispatch (os_cpu_a.S) is the single prologue the VBR routes all PIC vectors to; it
*  computes the source index (PSR_VEC - 32) and calls OS_CPU_ISR_Table[src](src).  This mirrors the
*  stock's common dispatcher @0x1064a + software table @0x4524c.  The table is a non-static global so
*  the dispatcher can reference it by symbol.
*/
OS_CPU_ISR_FNCT  OS_CPU_ISR_Table[64];

static void  BSP_ISR_Default (CPU_INT32U src)
{
    (void)src;                          /* an unregistered source fired: ignore (do not fault) */
}

void  OS_CPU_ISR_TblInit (void)
{
    CPU_INT32U i;
    for (i = 0u; i < 64u; i++) {
        OS_CPU_ISR_Table[i] = BSP_ISR_Default;
    }
}

void  OS_CPU_ISR_Reg (CPU_INT32U src, OS_CPU_ISR_FNCT fn)
{
    if (src < 64u) {
        OS_CPU_ISR_Table[src] = (fn != (OS_CPU_ISR_FNCT)0) ? fn : BSP_ISR_Default;
    }
}

/* -------------------------------------------------------------- timer ---- */
/*
*  Timer-tick source handler (PIC source 1).  The common dispatcher has already done OSIntEnter and
*  the PIC EOI; this clears the timer device (drops ch0's line so the next expiry is a fresh edge) and
*  runs the RTOS tick.  Registered via OS_CPU_ISR_Reg(1, ...) in BSP_TickInit.
*/
static void  BSP_TickHandler (CPU_INT32U src)
{
    (void)src;
    (void)TMR_CH0_EOI;                 /* clear the timer channel                */
    OSTimeTick();                       /* uC/OS-III tick                        */
}

/*
*  Program timer channel 0 for a periodic tick at OS_CFG_TICK_RATE_HZ, route PIC source 1 to CPU
*  vector 33, and register the tick handler in the software vector table.
*/
void  BSP_TickInit (u32 tick_rate_hz)
{
    u32 reload = (tick_rate_hz != 0u) ? (TMR_APB_HZ / tick_rate_hz) : 0xFFFFFFFFu;

    OS_CPU_ISR_Reg(1u, BSP_TickHandler);   /* PIC source 1 (timer ch0) -> BSP_TickHandler */

    PIC_VECTOR = 32u;                  /* vector0 = 32 -> source 1 fires CPU vector 33 */
    PIC_MASK  &= ~(1u << 1);           /* unmask PIC source 1 (the timer)        */

    TMR_CH0_CTRL = 0u;                 /* disable while programming              */
    TMR_CH0_LOAD = reload;             /* count-down reload                      */
    TMR_CH0_CTRL = TMR_CTRL_ENABLE | TMR_CTRL_MODE;   /* periodic, unmasked     */
}
