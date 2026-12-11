/*
*  bsp.h -- shared BSP declarations for the debug facilities (UART RX + crash record).
*  (TX helpers BSP_UART_Puts/Putc/PutHex are declared locally per-file, as the rest of the tree does.)
*/
#ifndef  BSP_H
#define  BSP_H

typedef unsigned int  bsp_u32;

/* Crash record populated by BSP_FaultReport (bsp.c) before the faithful fault spin, so the debuglink
*  command channel can report the last captured fault (EPC/EPSR/vec) to the host exploit tool. */
typedef struct {
    bsp_u32  valid;     /* 0 until a fault is captured                                                  */
    bsp_u32  vec;       /* exception vector number (2 = access error, etc.)                             */
    bsp_u32  epc;       /* faulting PC (= the value that landed on the saved return address)            */
    bsp_u32  epsr;      /* saved PSR at fault                                                           */
} BSP_CRASH;

extern BSP_CRASH  g_crash;

int   BSP_UART_RxReady (void);     /* non-zero if a received byte is waiting                            */
int   BSP_UART_Getc    (void);     /* blocking polled read of one byte (0..255)                        */
#ifdef HW
void  BSP_ClockInit    (void);     /* program the PLL (captured 1:1 from the stock's 0x12480)           */
void  BSP_HwInit       (void);     /* real-hardware early init (clock + UART baud + boot GPIO)          */
#endif
void  BSP_UART_Putc    (char c);
void  BSP_UART_Puts    (const char *s);
void  BSP_UART_PutHex  (bsp_u32 v);

#endif
