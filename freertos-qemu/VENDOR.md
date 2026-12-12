# Vendored third-party code — provenance & licenses

All vendored code here is MIT-licensed and redistributable (unlike the Micrium
µC/OS-III source in `../ucos3-qemu/`, which is not and is fetched there instead).

## RadioFoundry FreeRTOS CK803S port + reassembler
- `vendor/port/{port.c,portasm.S,portmacro.h}` — the FreeRTOS port for the
  C-SKY CK803S in the HR_C7000.
- `src/dmr/dmrData.{c,h}` — the DMR data reassembler.
- Source: `https://github.com/RadioFoundry/RadioFoundry`
- Pinned commit: `f2e232028838a4f23ee88f7fc89dc376d574562c`
- `dmrData.c` carries the demo's `CONFIG_VULN_DEMO_REASSEMBLER`-gated change
  (OFF by default upstream); the diff is in `../freertos-patch/dmrData.c.diff`.
  A real cross-repo view of that one change against RadioFoundry's own file:
  `https://github.com/MAVProxyUser/RadioFoundry/compare/f2e232028838a4f23ee88f7fc89dc376d574562c...reassembler-vuln-demo`
- License: MIT (see the SPDX headers in each file).

## FreeRTOS-Kernel subset
- `vendor/freertos-kernel/{tasks,list,queue,timers}.c`, `portable/heap_4.c`,
  `include/*.h` — from FreeRTOS-Kernel (Amazon.com, Inc.).
- License: MIT.
- Only the subset the demo links is vendored; unused kernel modules are omitted.

Nothing here is the stock Baofeng firmware or any vendor binary blob.
