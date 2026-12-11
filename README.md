# Baofeng DMR data-path memory corruption — an end-to-end lesson

A self-contained, reproducible walkthrough of a received-DMR-data memory-corruption
bug in Baofeng handheld firmware: from the one-line mistake, to a proven out-of-bounds
**write primitive**, to a full **control-flow hijack / RCE** on an RTOS-accurate model
of the real radio — with every claim backed by a captured artifact in [`proofs/`](proofs/).

> Authorized security research on the author's own hardware. Everything here runs in
> an emulator or as a host unit test. No RF is transmitted by anything in this repo.

## The bug in one sentence

The firmware reassembles a multi-block DMR data message into one fixed buffer using a
running byte offset that is **never bounded against the buffer size** — so a sender who
is merely on-channel can transmit more data blocks than the buffer holds and walk the
copy off the end of the buffer, choosing both **where** (how many blocks) and **what**
(the block payload). CWE-787 (OOB write) → CWE-123 (write-what-where). No pairing, no
auth, no user interaction.

## Why there are two halves (read this first)

The bug exists in two firmware families that run **different RTOSes**, and the two
halves of this repo deliberately separate the *bug* from its *weaponization*:

| | `freertos-patch/` | `ucos3-qemu/` |
|---|---|---|
| Firmware | open **RadioFoundry / Open25** (DM-32) | model of stock Baofeng **DM-32 `.032`** |
| RTOS | **FreeRTOS** | **µC/OS-III** |
| Shows | the **write primitive** (OOB write) | the **full RCE chain** (write → PC control → code exec) |
| Proof | host AddressSanitizer unit test | `qemu-system-cskyv2` end-to-end run |
| Needs hardware? | no | no |

The open RadioFoundry reassembler is actually the **fixed** version — it keeps the one
bounds check stock lacks. So the FreeRTOS half re-introduces that single missing check's
absence (compile-time gated, off by default) to demonstrate the write primitive against
*the latest open-source code*. The real radio runs **µC/OS-III**, so the weaponized RCE
is demonstrated on a µC/OS-III proxy using that RTOS's own exploitation primitives
(`OS_TCB.StkPtr` pivot, deferred-callback function pointers, no-NX executable RAM) — not
a FreeRTOS re-model. See [`docs/04-rtos-split.md`](docs/04-rtos-split.md).

## Layout

```
README.md                     <- you are here
docs/
  01-the-bug.md               the reassembler mistake: stock (buggy) vs open (fixed)
  02-freertos-write-primitive.md   the gated patch + host ASan proof
  03-ucos3-weaponization.md   write -> fn-ptr/StkPtr -> shellcode -> (shimmed) TX, in QEMU
  04-rtos-split.md            FreeRTOS vs uC/OS-III, and why it matters to exploitation
freertos-patch/
  dmrData.c.diff              one-site, CONFIG_VULN_DEMO_REASSEMBLER-gated patch
  dmrDataVulnDemoTest.c       host PoC driving the real reassembler
ucos3-qemu/                   uC/OS-III CK803S testbed (builds with csky-elf, runs on QEMU)
  src/ bsp/ host/ Makefile    first-party code (see BUILD.md; vendor/ RTOS not redistributed)
proofs/
  freertos-host-safe.log      SAFE build rejects the overflow (RX_ERROR)
  freertos-host-vuln-asan.log VULN build: ASan global-buffer-overflow WRITE
  ucos3-qemu-run.log          QEMU: counter self-hijack -> fn-ptr -> shellcode -> TX; EPC=PC
```

## Reproduce in two commands

**Write primitive (no hardware, ~5 s):**
```bash
cd freertos-patch   # see 02-freertos-write-primitive.md for the exact clang line
# SAFE -> "PASS ... RX_ERROR";  VULN (-DCONFIG_VULN_DEMO_REASSEMBLER=1) -> ASan OOB WRITE
```

**Full RCE on the µC/OS-III proxy (no hardware):**
```bash
cd ucos3-qemu       # supply vendor/ (see vendor/README.md) + csky-elf + qemu-system-cskyv2
make && make run    # prints the PWNED chain; 'timeout' kills QEMU -> Error 124 is expected
```

## Honesty / scope

- The host test proves the **write primitive** deterministically under ASan; it is not,
  by itself, RCE.
- The µC/OS-III QEMU run demonstrates the **complete chain** (arbitrary write → control
  of a called function pointer → injected-shellcode execution under no-NX, plus an EPC
  oracle showing the saved return address is attacker-controlled) on a faithful model of
  the real SoC (C-SKY CK803S, µC/OS-III). It is a model, validated against the stock
  firmware's reversed structures (`ucos3-qemu/FIDELITY_AUDIT.md`), not the retail image.
- Transmitter "keying" in the QEMU run is a **shim** that counts/captures the TX key — no
  RF is produced. On-radio steps are attended-only and gated behind `HW_TX_ENABLE`.
