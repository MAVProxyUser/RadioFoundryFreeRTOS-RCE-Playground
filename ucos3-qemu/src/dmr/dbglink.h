/*
*********************************************************************************************************
*   dbglink -- a request-driven debug/command channel over the BSP UART, so an external host tool can
*   DRIVE the exploit primitives interactively (inject frames, fire the bugs, peek/poke memory, read the
*   crash record / TX state). This is the uC/OS-III analogue of the stock instrumented-testbed's
*   debuglink command interface (cmd 0x25, request-driven) -- the "same debug facilities we use now",
*   re-homed on the native RTOS so the exploit can be tooled in an environment close to the real radio.
*
*   The channel is full-duplex over one serial line (just like the digirig on the real radio). In QEMU
*   it is the `-serial` chardev; for interactive host tooling, run QEMU with `-serial tcp::PORT,server`
*   and connect host/dbglink.py.
*
*   Wire protocol (binary, resync-safe against interleaved ASCII logs):
*     request : A5 5A  CMD  LEN(2 LE)  PAYLOAD[LEN]  CKSUM
*     response: 5A A5  CMD  STATUS  LEN(2 LE)  PAYLOAD[LEN]  CKSUM
*     CKSUM = sum(CMD .. last payload byte) & 0xFF.  The host scans for the 5A A5 response magic and
*     ignores any human-readable boot/oracle text on the same line.
*********************************************************************************************************
*/
#ifndef  DBGLINK_H
#define  DBGLINK_H

#include <os.h>

/* command codes */
#define  DBG_CMD_PING            0x01u   /* -> payload "UCOS-DBG1"                                      */
#define  DBG_CMD_PEEK            0x10u   /* req: addr(4) len(2)       -> payload: len bytes             */
#define  DBG_CMD_POKE            0x11u   /* req: addr(4) data[...]    -> status ok                      */
#define  DBG_CMD_INJECT_APRS     0x20u   /* req: burst(1) data[...]   -> fires bug#1 path (addAprsRec)  */
#define  DBG_CMD_INJECT_DMR      0x21u   /* req: burst(1) data[...]   -> fires bug#2 path (reassembler) */
#define  DBG_CMD_READ_CRASH      0x30u   /* -> payload: valid(1) vec(4) epc(4) epsr(4)                  */
#define  DBG_CMD_READ_TX         0x31u   /* -> payload: key_cnt(4) last_slot(4) frame_cnt(4)            */
#define  DBG_CMD_REASM_STATE     0x40u   /* -> payload: counter(4) max(2) buffer_addr(4)               */
#define  DBG_CMD_REASM_ARBWRITE  0x41u   /* req: addr(4) data[...]    -> bug#2 write-what-where on demand*/
#define  DBG_CMD_REASM_RESET     0x42u   /* -> re-init the reassembler                                  */
#define  DBG_CMD_JUMP            0x50u   /* req: addr(4) -> ack, then ints-off jump to addr (flash stub) */

/* status codes */
#define  DBG_ST_OK               0x00u
#define  DBG_ST_BAD_CMD          0x01u
#define  DBG_ST_BAD_LEN          0x02u
#define  DBG_ST_BAD_CKSUM        0x03u

void  DbgLink_Init (void);
void  DbgLink_Task (void *p_arg);        /* for(;;) read a request frame, dispatch, send a response     */

#endif
