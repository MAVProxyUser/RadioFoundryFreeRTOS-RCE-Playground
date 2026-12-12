/* SPDX-License-Identifier: MIT
 * Platform hooks the FreeRTOS CK803S port (port.c / portasm.S) expects the BSP
 * to supply. On the real HR_C7000 these live in platform/hrc7000/time.c; here
 * bsp/bsp.c provides them against the QEMU -M dm32 DesignWare timer + PIC.
 */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>

/* Timer identifiers (only the RTOS tick is used in this demo). */
typedef enum { TIMER_TICK = 0 } hrc_timer_t;

/* Program the periodic RTOS tick (DW APB timer ch0 -> PIC source 1 -> vec 33),
 * register vPortTickHandler, unmask the source. Called from xPortStartScheduler. */
void hrc_tick_start(uint32_t tick_rate_hz);

/* Acknowledge (clear) a timer's interrupt at the device. Called from vPortTickHandler. */
void hrc_timer_ack(hrc_timer_t which);

/* Interrupt dispatch table indexed by PIC source (vector - 32); portasm.S jsr's
 * hrc_irq_table[src]. Fault stack pointer read by hrc_fault_entry. */
extern void (*hrc_irq_table[64])(void);
extern uint32_t hrc_fault_sp;

#endif /* PLATFORM_H */
