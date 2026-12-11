/*
*   cds_task -- the DMR data task, mirroring the stock `cds` task (TCB@0x3a284): it blocks on decoded
*   RX frames and dispatches them to the APRS store (bug#1) or the DMR reassembler (bug#2). This is the
*   task whose stack bug#1 smashes and in whose context bug#2's arbitrary write executes.
*/
#ifndef  CDS_TASK_H
#define  CDS_TASK_H

#include <os.h>
#include "reasm.h"

extern reasm_t  g_cds_reasm;            /* the reassembly state (stock 0x3bfd4)                       */

void  CdsTask (void *p_arg);            /* uC/OS-III task entry: for(;;) RxShim_Pend -> dispatch       */

#endif
