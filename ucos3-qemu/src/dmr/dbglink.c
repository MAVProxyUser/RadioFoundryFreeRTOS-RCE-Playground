/*
*  dbglink -- request-driven debug/command channel (see dbglink.h). A uC/OS-III task reads binary command
*  frames from the BSP UART, executes them against the exploit harness, and writes binary responses back
*  over the same UART. This lets host/dbglink.py drive the bugs interactively, the same way the stock
*  instrumented testbed is driven -- but in the native RTOS environment.
*/
#include "dbglink.h"
#include "rx_shim.h"
#include "tx_shim.h"
#include "cds_task.h"
#include "reasm.h"
#include "../../bsp/bsp.h"
#ifdef HW
extern void  Ui_Refresh (void);           /* app.c: redraw the LCD status screen (HW build) */
#endif

extern void  BSP_TickInit (CPU_INT32U tick_rate_hz);

#define  DBG_REQ_MAX   512u             /* max request payload                                         */
#define  DBG_RSP_MAX   512u             /* max response payload                                        */
#define  DBG_PEEK_MAX  256u             /* cap a single PEEK                                           */

static  CPU_INT08U  req_buf[DBG_REQ_MAX];
static  CPU_INT08U  rsp_buf[DBG_RSP_MAX];

/* ---- little-endian helpers ---- */
static  CPU_INT16U  rd16 (const CPU_INT08U *p) { return (CPU_INT16U)(p[0] | (p[1] << 8)); }
static  CPU_INT32U  rd32 (const CPU_INT08U *p)
{
    return (CPU_INT32U)p[0] | ((CPU_INT32U)p[1] << 8) | ((CPU_INT32U)p[2] << 16) | ((CPU_INT32U)p[3] << 24);
}
static  CPU_INT16U  put32 (CPU_INT08U *p, CPU_INT16U o, CPU_INT32U v)
{
    p[o] = (CPU_INT08U)(v & 0xffu);        p[o+1] = (CPU_INT08U)((v >> 8) & 0xffu);
    p[o+2] = (CPU_INT08U)((v >> 16) & 0xffu); p[o+3] = (CPU_INT08U)((v >> 24) & 0xffu);
    return (CPU_INT16U)(o + 4u);
}
static  CPU_INT16U  put16 (CPU_INT08U *p, CPU_INT16U o, CPU_INT16U v)
{
    p[o] = (CPU_INT08U)(v & 0xffu); p[o+1] = (CPU_INT08U)((v >> 8) & 0xffu);
    return (CPU_INT16U)(o + 2u);
}

/* ---- frame I/O over the UART ---- */
static  void  send_response (CPU_INT08U cmd, CPU_INT08U status, const CPU_INT08U *payload, CPU_INT16U len)
{
    CPU_INT08U  sum = 0u;
    CPU_INT16U  i;

    BSP_UART_Putc((char)0x5A); BSP_UART_Putc((char)0xA5);     /* response magic                       */
    BSP_UART_Putc((char)cmd);                   sum = (CPU_INT08U)(sum + cmd);
    BSP_UART_Putc((char)status);                sum = (CPU_INT08U)(sum + status);
    BSP_UART_Putc((char)(len & 0xffu));         sum = (CPU_INT08U)(sum + (len & 0xffu));
    BSP_UART_Putc((char)((len >> 8) & 0xffu));  sum = (CPU_INT08U)(sum + ((len >> 8) & 0xffu));
    for (i = 0u; i < len; i++) {
        BSP_UART_Putc((char)payload[i]);        sum = (CPU_INT08U)(sum + payload[i]);
    }
    BSP_UART_Putc((char)sum);
}

/* Read one request frame into req_buf. Returns the command byte and sets *p_len / *p_ok. Resync-safe:
*  it scans the byte stream for the A5 5A request magic, skipping any other bytes. */
static  CPU_INT08U  read_request (CPU_INT16U *p_len, int *p_ok)
{
    CPU_INT08U  cmd, lo, hi, sum, got;
    CPU_INT16U  len, i;

    for (;;) {                                           /* hunt for A5 5A                              */
        if ((CPU_INT08U)BSP_UART_Getc() != 0xA5u) { continue; }
        if ((CPU_INT08U)BSP_UART_Getc() == 0x5Au) { break; }
    }
    cmd = (CPU_INT08U)BSP_UART_Getc();
    lo  = (CPU_INT08U)BSP_UART_Getc();
    hi  = (CPU_INT08U)BSP_UART_Getc();
    len = (CPU_INT16U)(lo | (hi << 8));
    sum = (CPU_INT08U)(cmd + lo + hi);

    if (len > DBG_REQ_MAX) {                              /* drain + reject oversized                   */
        for (i = 0u; i < len; i++) { (void)BSP_UART_Getc(); }
        (void)BSP_UART_Getc();                           /* cksum byte                                 */
        *p_len = 0u; *p_ok = 0; return cmd;
    }
    for (i = 0u; i < len; i++) {
        req_buf[i] = (CPU_INT08U)BSP_UART_Getc();
        sum = (CPU_INT08U)(sum + req_buf[i]);
    }
    got = (CPU_INT08U)BSP_UART_Getc();                   /* received cksum                             */
    *p_len = len;
    *p_ok  = (got == sum) ? 1 : 0;
    return cmd;
}

/* ---- command dispatch ---- */
static  void  dispatch (CPU_INT08U cmd, CPU_INT16U len)
{
    switch (cmd) {

    case DBG_CMD_PING: {
        static const char *v = "UCOS-DBG1";
        CPU_INT16U n = 0u;
        while (v[n] != '\0' && n < DBG_RSP_MAX) { rsp_buf[n] = (CPU_INT08U)v[n]; n++; }
        send_response(cmd, DBG_ST_OK, rsp_buf, n);
        break;
    }

    case DBG_CMD_PEEK: {
        CPU_INT32U addr; CPU_INT16U n, i; const volatile CPU_INT08U *src;
        if (len != 6u) { send_response(cmd, DBG_ST_BAD_LEN, 0, 0u); break; }
        addr = rd32(&req_buf[0]);
        n    = rd16(&req_buf[4]);
        if (n > DBG_PEEK_MAX) { n = DBG_PEEK_MAX; }
        src = (const volatile CPU_INT08U *)addr;
        for (i = 0u; i < n; i++) { rsp_buf[i] = src[i]; }
        send_response(cmd, DBG_ST_OK, rsp_buf, n);
        break;
    }

    case DBG_CMD_POKE: {
        CPU_INT32U addr; CPU_INT16U i; volatile CPU_INT08U *dst;
        if (len < 4u) { send_response(cmd, DBG_ST_BAD_LEN, 0, 0u); break; }
        addr = rd32(&req_buf[0]);
        dst  = (volatile CPU_INT08U *)addr;
        for (i = 4u; i < len; i++) { dst[i - 4u] = req_buf[i]; }
        send_response(cmd, DBG_ST_OK, 0, 0u);
        break;
    }

    case DBG_CMD_INJECT_APRS:
    case DBG_CMD_INJECT_DMR: {
        rx_type_t  t = (cmd == DBG_CMD_INJECT_APRS) ? RX_APRS : RX_DMR_LC;
        CPU_INT08U burst;
        CPU_INT16U dlen;
        if (len < 1u) { send_response(cmd, DBG_ST_BAD_LEN, 0, 0u); break; }
        burst = req_buf[0];
        dlen  = (CPU_INT16U)(len - 1u);
        if (dlen > RX_FRAME_MAX) { dlen = RX_FRAME_MAX; }
        RxShim_Inject(t, burst, &req_buf[1], dlen);       /* -> cds task -> the real parser (the bug)   */
        send_response(cmd, DBG_ST_OK, 0, 0u);
        break;
    }

    case DBG_CMD_READ_CRASH: {
        CPU_INT16U o = 0u;
        rsp_buf[o++] = (CPU_INT08U)(g_crash.valid ? 1u : 0u);
        o = put32(rsp_buf, o, g_crash.vec);
        o = put32(rsp_buf, o, g_crash.epc);
        o = put32(rsp_buf, o, g_crash.epsr);
        send_response(cmd, DBG_ST_OK, rsp_buf, o);
        break;
    }

    case DBG_CMD_READ_TX: {
        const tx_capture_t *tx = TxShim_Get();
        CPU_INT16U o = 0u;
        o = put32(rsp_buf, o, tx->key_cnt);
        o = put32(rsp_buf, o, tx->last_key_slot);
        o = put32(rsp_buf, o, tx->frame_cnt);
        send_response(cmd, DBG_ST_OK, rsp_buf, o);
        break;
    }

    case DBG_CMD_REASM_STATE: {
        CPU_INT16U o = 0u;
        o = put32(rsp_buf, o, g_cds_reasm.counter);
        o = put16(rsp_buf, o, g_cds_reasm.max);
        o = put32(rsp_buf, o, (CPU_INT32U)&g_cds_reasm.buffer[0]);
        send_response(cmd, DBG_ST_OK, rsp_buf, o);
        break;
    }

    case DBG_CMD_REASM_ARBWRITE: {
        CPU_INT32U addr; CPU_INT16U dlen;
        if (len < 4u) { send_response(cmd, DBG_ST_BAD_LEN, 0, 0u); break; }
        addr = rd32(&req_buf[0]);
        dlen = (CPU_INT16U)(len - 4u);
        if (dlen > 255u) { dlen = 255u; }
        Reasm_ArbWrite(&g_cds_reasm, addr, &req_buf[4], (CPU_INT08U)dlen);  /* bug#2 primitive on demand */
        send_response(cmd, DBG_ST_OK, 0, 0u);
        break;
    }

    case DBG_CMD_REASM_RESET:
        Reasm_Init(&g_cds_reasm);
        send_response(cmd, DBG_ST_OK, 0, 0u);
        break;

    case DBG_CMD_JUMP: {
        /* Reflash-at-will: the host POKEs a flash stub (Open25's universal stub) into free RAM, then JUMPs
         * to it. We ack, let the UART drain, turn interrupts off and hand the CPU to the stub -- it owns the
         * radio from here (reflashes the app via the LCSFC, then resets). Never returns. */
        void (*fn)(void);
        volatile CPU_INT32U d;
        if (len < 4u) { send_response(cmd, DBG_ST_BAD_LEN, 0, 0u); break; }
        fn = (void (*)(void))(CPU_ADDR)rd32(&req_buf[0]);
        send_response(cmd, DBG_ST_OK, 0, 0u);
        for (d = 0u; d < 300000u; d++) { }          /* let the ack drain out of the UART                */
        __asm__ volatile ("psrclr ie");             /* interrupts off: hand the CPU over cleanly         */
        fn();
        for (;;) { }                                 /* the stub does not return                          */
    }

    default:
        send_response(cmd, DBG_ST_BAD_CMD, 0, 0u);
        break;
    }
}

void  DbgLink_Init (void) { }

void  DbgLink_Task (void *p_arg)
{
    CPU_INT08U cmd;
    CPU_INT16U len;
    int        ok;

    (void)p_arg;
    BSP_TickInit(OS_CFG_TICK_RATE_HZ);                    /* arm the tick so delays elsewhere work      */
    BSP_UART_Puts("[dbglink] command channel up (A5 5A | 5A A5); drive with host/dbglink.py\n");

    for (;;) {
#ifdef HW
        Ui_Refresh();                     /* redraw the LCD between commands (no serial RX is in flight) */
#endif
        cmd = read_request(&len, &ok);
        if (!ok) { send_response(cmd, DBG_ST_BAD_CKSUM, 0, 0u); continue; }
        dispatch(cmd, len);
    }
}
