/* SPDX-License-Identifier: MIT
 * Minimal stand-in for RadioFoundry core/config.h, holding ONLY what the real
 * reassembler (core/dmr/dmrData.{c,h}) and the FreeRTOS port (port.c) reference
 * in this standalone vuln-demo build. The production build pulls the full
 * core/config.h; nothing here changes the reassembler's logic.
 *
 * The one thing that matters: RFOUNDRY_CPU_RAM places the big reassembly
 * buffers (dmrDataRxPacket, txPacket, ipPacket) in a dedicated .cpuram section
 * so the linker can put the attack target (a FreeRTOS timer control block)
 * immediately after them -- making the linear out-of-bounds write reachable,
 * exactly as it is on the stock radio where these buffers sit in CPU RAM.
 */
#ifndef DEMO_CONFIG_H
#define DEMO_CONFIG_H

#define RFOUNDRY_CPU_RAM            __attribute__((section(".cpuram")))
#define RFOUNDRY_CPU_RAM_NOINIT     __attribute__((section(".cpuram")))

/* Optional reassembler features compiled OUT for the minimal demo (the OOB
 * write is in the core block-copy path, independent of all of these). */
#define CONFIG_DMR_PRIVACY       0
#define CONFIG_DMR_UDP_COMPRESS  0
#define CONFIG_DMR_TMS           0

/* The FreeRTOS port's optional crash-log watchdog hook: off (no app/watchdog.h). */
#define CONFIG_WATCHDOG          0
#define CONFIG_CRASH_LOG         0

#endif /* DEMO_CONFIG_H */
