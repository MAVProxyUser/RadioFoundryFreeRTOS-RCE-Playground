# 04 — FreeRTOS vs µC/OS-III, and why it matters

The same reassembler bug class lives in firmware that runs **two different RTOSes**. The
bug (the OOB write) is identical in shape; the **exploitation** diverges completely because
it depends on RTOS-specific memory structures. Mixing them up is the single easiest way to
"prove" an exploit that doesn't actually apply to the target device.

## Which firmware runs which

| Firmware | RTOS | Evidence |
|---|---|---|
| Open **RadioFoundry / Open25** (DM-32) | **FreeRTOS** | `FreeRTOS.h` / `xTaskCreate` / `configMAX_PRIORITIES` throughout `core/`; FreeRTOS-Kernel pinned in `sources.lock.json`; no µC/OS references anywhere |
| Stock Baofeng **DM-32 `.032`** (the retail radio) | **µC/OS-III** | reversed `OS_TCB` layout, tick-hook, timer-callback and segment allocator all match µC/OS-III; confirmed on the real unit |

So: the code you can *read and compile* (open) is FreeRTOS; the device you actually
*attack* (retail) is µC/OS-III.

## Why the write primitive ports but the RCE does not

The write is just `memcpy(buffer + counter, block, len)` with no clamp — pure C, no RTOS
dependency. It reproduces anywhere the reassembler does (hence the FreeRTOS host PoC in
[02](02-freertos-write-primitive.md)).

Turning the write into PC-control needs a code pointer you can reach and that the firmware
will later call. Those pointers are RTOS-specific:

| Primitive | µC/OS-III (stock / `ucos3-qemu/`) | FreeRTOS (open) |
|---|---|---|
| Current task's saved SP | `OS_TCB.StkPtr` at offset 0x00 | `pxCurrentTCB->pxTopOfStack` |
| Periodic callback you can hijack | `OS_TMR` callback / `OS_AppTimeTickHookPtr` | timer-service `pxCallbackFunction`, `xTimerCreate` |
| Deferred work function pointer | deferred-callback slot (`g_defcb`) | queue/task notification handlers |
| Memory model near the buffer | µC/OS-III bump segments, no inline metadata | FreeRTOS heap_4 blocks with inline link headers |

The *techniques* rhyme, but the offsets, structure layouts, and reachable pointers are
different. A chain proven on FreeRTOS does **not** transfer to the µC/OS-III retail radio
without re-derivation, and vice-versa.

## The consequence for this repo

- The **write primitive** is shown on FreeRTOS because that is the open code a reader can
  inspect, build, and sanitize today (`freertos-patch/`).
- The **weaponized RCE** is shown on µC/OS-III because that is what the real radio runs, and
  it uses the *original* primitives reversed from the stock firmware (`ucos3-qemu/`).

When the earlier research re-modeled the primitives for FreeRTOS, it was proving the bug
against the open code — but the device-accurate exploit belongs on µC/OS-III. This split is
deliberate so neither half overclaims: the FreeRTOS half never pretends to be RCE on the
retail radio, and the µC/OS-III half is explicitly a validated model, not the retail image.

For the concrete, address-level view of *how* the two diverge — ASCII memory maps of the
reassembly object (counter adjacent to the buffer on µC/OS-III → self-hijack → arbitrary
write; offset a separate static on FreeRTOS → linear write into the adjacent object), the
shared 17-word CPU context frame, and the proof mapping — see
[05-mechanical-differences.md](05-mechanical-differences.md).
