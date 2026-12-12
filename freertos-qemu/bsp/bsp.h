/* SPDX-License-Identifier: MIT
 * BSP interface for the FreeRTOS CK803S / QEMU -M dm32 parity harness.
 */
#ifndef BSP_H
#define BSP_H

#include <stdint.h>

void     uart_putc(char c);
void     uart_puts(const char *s);
void     uart_puthex(uint32_t v);
void     uart_putdec(uint32_t v);

void     bsp_cpuram_zero(void);           /* zero the .cpuram region before use */
void     bsp_assert_failed(const char *file, int line);

/* Crash record filled by hrc_fault (CPU exception) -- the demo's PC-control oracle. */
typedef struct { uint32_t valid, vec, epc, psr; } bsp_crash_t;
extern volatile bsp_crash_t g_crash;

#endif /* BSP_H */
