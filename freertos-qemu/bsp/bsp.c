/* SPDX-License-Identifier: MIT
 * Board support for the FreeRTOS CK803S / QEMU -M dm32 parity harness.
 *
 * The hardware bring-up (UART, DW APB timer, PIC, fault capture) is the SAME
 * silicon as the uC/OS-III playground; only the RTOS glue differs. The
 * FreeRTOS port (portasm.S) owns the common interrupt entry and does the PIC
 * end-of-interrupt itself, then jsr's hrc_irq_table[source]; we register the
 * tick there. Compare with the uC/OS-III BSP's OS_CPU_ISR_Table dispatcher --
 * same table, same timer, same PIC, different kernel.
 *
 *  UART0 @ 0x14030000 : THR@+0x00, LSR@+0x14 (TEMT bit6 = TX ready).
 *  Timer @ 0x14000000 : DW APB ch0, LoadCount@+0, Ctrl@+8, EOI@+0xC; 84 MHz;
 *                       ch0 -> PIC source 1 -> CPU vector 33.
 *  PIC   @ 0x17000000 : MASK@+0x08 (1=masked), VECTOR@+0x0C (cpu vec = src+vec0),
 *                       COW1@+0x10 (eoi=4, written by portasm.S).
 */
#include <stdint.h>
#include "bsp.h"
#include "platform.h"

typedef volatile uint32_t vu32;
#define REG32(a)   (*(vu32 *)(a))

/* ---- UART0 ---- */
#define UART0_BASE   0x14030000u
#define UART_THR     REG32(UART0_BASE + 0x00u)
#define UART_LSR     REG32(UART0_BASE + 0x14u)
#define LSR_TEMT     0x40u

/* ---- DW APB timer ch0 ---- */
#define TMR_BASE     0x14000000u
#define TMR_CH0_LOAD REG32(TMR_BASE + 0x00u)
#define TMR_CH0_CTRL REG32(TMR_BASE + 0x08u)
#define TMR_CH0_EOI  REG32(TMR_BASE + 0x0Cu)
#define TMR_CTRL_ENABLE  0x1u
#define TMR_CTRL_MODE    0x2u
#define TMR_APB_HZ   84000000u

/* ---- PIC ---- */
#define PIC_BASE     0x17000000u
#define PIC_MASK     REG32(PIC_BASE + 0x08u)
#define PIC_VECTOR   REG32(PIC_BASE + 0x0Cu)

/* ---------------------------------------------------------------- UART ---- */
void uart_putc(char c)
{
    uint32_t spin = 200000u;
    while (((UART_LSR & LSR_TEMT) == 0u) && (--spin != 0u)) { }
    UART_THR = (uint32_t)(uint8_t)c;
}

void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') uart_putc('\r');
        uart_putc(*s++);
    }
}

void uart_puthex(uint32_t v)
{
    static const char hex[] = "0123456789abcdef";
    uart_putc('0'); uart_putc('x');
    for (int i = 28; i >= 0; i -= 4) uart_putc(hex[(v >> i) & 0xFu]);
}

void uart_putdec(uint32_t v)
{
    char buf[11]; int i = 0;
    if (v == 0u) { uart_putc('0'); return; }
    while (v && i < 10) { buf[i++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (i--) uart_putc(buf[i]);
}

/* ---- .cpuram zero (startup only zeroes .bss; the reassembly buffers live in .cpuram) ---- */
extern uint32_t __cpuram_start, __cpuram_end;
void bsp_cpuram_zero(void)
{
    for (uint32_t *p = &__cpuram_start; p < &__cpuram_end; p++) *p = 0u;
}

/* ---------------------------------------------------------- IRQ dispatch ---- */
static void isr_default(void) { }

void (*hrc_irq_table[64])(void) = {
    /* all entries default until registered */
    [0 ... 63] = isr_default,
};

/* ------------------------------------------------------------- RTOS tick ---- */
extern void vPortTickHandler(void);        /* port.c */

void hrc_tick_start(uint32_t tick_rate_hz)
{
    uint32_t reload = (tick_rate_hz != 0u) ? (TMR_APB_HZ / tick_rate_hz) : 0xFFFFFFFFu;

    hrc_irq_table[1] = vPortTickHandler;   /* PIC source 1 (timer ch0) */
    PIC_VECTOR = 32u;                      /* vector0 = 32 -> source 1 = CPU vector 33 */
    PIC_MASK  &= ~(1u << 1);               /* unmask source 1 */

    TMR_CH0_CTRL = 0u;
    TMR_CH0_LOAD = reload;
    TMR_CH0_CTRL = TMR_CTRL_ENABLE | TMR_CTRL_MODE;   /* periodic */
}

void hrc_timer_ack(hrc_timer_t which)
{
    (void)which;
    (void)TMR_CH0_EOI;                     /* read clears the channel interrupt */
}

/* ----------------------------------------------------------- fault oracle ---- */
/* Separate stack for the CPU-exception path (hrc_fault_entry switches sp here). */
static uint32_t fault_stack[256];
uint32_t hrc_fault_sp = (uint32_t)(fault_stack + 256);

volatile bsp_crash_t g_crash = { 0u, 0u, 0u, 0u };

/* Frame built by hrc_fault_entry (portasm.S), 17 words low->high:
 *   [0..13] r0..r13   [14] r15   [15] PSR(epsr)   [16] PC(epc) */
void hrc_fault(uint32_t *frame, uint32_t vec)
{
    uint32_t epc = frame[16], psr = frame[15];
    g_crash.valid = 1u; g_crash.vec = vec; g_crash.epc = epc; g_crash.psr = psr;
    uart_puts("\n########## CPU FAULT (crash-capture oracle) ##########\n");
    uart_puts("  vec="); uart_puthex(vec);
    uart_puts("  (1=misalign 2=access 3=divz 4=illegal 5=priv)\n");
    uart_puts("  EPC="); uart_puthex(epc);
    uart_puts("  <- faulting PC = value that landed on the saved return address\n");
    uart_puts("  PSR="); uart_puthex(psr); uart_puts("\n");
    uart_puts("  If EPC matches the injected overflow bytes, the exploit CONTROLS PC.\n");
    uart_puts("######################################################\n");
    for (;;) { }   /* stock behavior: hard lock (br .) */
}

void bsp_assert_failed(const char *file, int line)
{
    (void)file; (void)line;
    uart_puts("\n[assert] FreeRTOS configASSERT failed\n");
    for (;;) { }
}
