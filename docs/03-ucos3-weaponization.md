# 03 — Weaponization on the real RTOS (µC/OS-III, in QEMU)

The write primitive is RTOS-agnostic. Turning it into code execution is **not** — it
depends on what sits in memory near the buffer and how the OS stores the pointers it will
later dereference. The real Baofeng DM-32 `.032` runs **µC/OS-III** on a C-SKY **CK803S**
core (no MMU, no NX, no ASLR, no stack canary). `ucos3-qemu/` is a µC/OS-III CK803S testbed
built to be structurally faithful to that firmware (see `ucos3-qemu/FIDELITY_AUDIT.md`),
driven by an RX shim that feeds off-air-shaped bursts into the same parser path, and run on
`qemu-system-cskyv2 -M dm32`.

## What the testbed establishes first (environment facts)

From `proofs/ucos3-qemu-run.log`:

- `offsetof StkPtr = 0x00000000  (stock: 0x00)` — the µC/OS-III `OS_TCB` layout matches the
  reversed stock radio; the task's saved stack pointer is the first field.
- `stack stub returned 0x000000ab` — RAM is **executable** (CK803S nommu, no NX): bytes you
  write can be run.
- A reversed stock bump-allocator / segment model with no inline block metadata (so the
  avenues are adjacent-object and descriptor/PCB corruption, documented inline).

## The chain (all in one QEMU run)

1. **Bug #2 → arbitrary write.** Marching the uncapped reassembler counter past the buffer
   self-corrupts the counter itself:
   `g_cds_reasm.counter after the march = 0xdeadbf05` — the next copy targets
   `buffer + counter`, an attacker-placed address. (Write-what-where, shown non-fatally.)

2. **Arbitrary write → control of a called function pointer.** The write sets a
   deferred-callback slot's function pointer (`g_defcb.slot[0].fn`) to `&Pwned2`. When the
   service task drains the callback, it calls the attacker's target:
   ```
   ########## PWNED2: bug#2 control-flow hijack ##########
   [TX-SHIM] *** TX KEYED *** slot=2 (exploit reached the transmitter; captured, NOT emitted)
   ```
   (The TX "key" is a shim that captures the attempt; no RF.)

3. **Arbitrary write → injected shellcode execution.** Because RAM is executable, the write
   plants a few bytes of CK803 code and redirects a pointer to it:
   `g_sc_mark after drain = 0x0000005c -> INJECTED SHELLCODE EXECUTED` (full arbitrary code
   execution via the bug + no-NX).

4. **Bug #1 (sibling APRS overflow) → PC-control oracle.** A separate oversized record
   overruns a saved return address; the fault handler prints the faulting PC:
   ```
   EPC=0x77767574  <- faulting PC = the value that landed on the saved return address
   ```
   `0x77767574` is the attacker's ramp bytes (`t u v w`), i.e. the saved return address — and
   therefore PC — is fully attacker-controlled. On the stock radio the path from here is the
   observed hard lock (interrupts off, spin).

## Why these primitives and not FreeRTOS ones

`OS_TCB.StkPtr`-pivoting, the deferred-callback function-pointer table, and no-NX shellcode
are µC/OS-III / CK803S facts. They are the *original* primitives reversed from the stock
radio — not ported from the FreeRTOS build. If you only had the FreeRTOS half you would
prove the write but would have to re-derive the weaponization against FreeRTOS's `pxCurrentTCB`
and task structures, which is a different target. See
[04-rtos-split.md](04-rtos-split.md).
