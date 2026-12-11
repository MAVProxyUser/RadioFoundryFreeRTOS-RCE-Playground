/* Bare-metal UART bring-up for the CK803S / QEMU -M dm32 playground.
 * UART0 @ 0x14030000 (csky_uart): THR @ +0x00, LSR @ +0x14 (THRE = 0x20). */
#define UART0      0x14030000u
#define UART_THR   (*(volatile unsigned int *)(UART0 + 0x00u))
#define UART_LSR   (*(volatile unsigned int *)(UART0 + 0x14u))
#define LSR_TEMT   0x40u   /* transmitter empty = ready (csky_uart is in FIFO mode:
                            * THRE/bit5 has inverted polarity, so poll TEMT instead) */

static void uart_putc(char c)
{
    while ((UART_LSR & LSR_TEMT) == 0u) { }
    UART_THR = (unsigned int)(unsigned char)c;
}

static void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

int main(void)
{
    uart_puts("\n==== uC/OS-III CK803S playground ====\n");
    uart_puts("BSP bring-up OK: running from IRAM @0x10000, UART0 @0x14030000.\n");
    uart_puts("Next: add the C-SKY uC/OS-III port + 2 tasks + tick.\n");
    for (;;) { }
    return 0;
}
