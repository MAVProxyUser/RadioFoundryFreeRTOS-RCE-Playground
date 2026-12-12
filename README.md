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

## Why there are three artifacts (read this first)

The bug exists in two firmware families that run **different RTOSes**. This repo
deliberately separates the *bug* from its *weaponization*, and now carries a complete
chain on **each** RTOS:

| | `freertos-patch/` | `freertos-qemu/` | `ucos3-qemu/` |
|---|---|---|---|
| Firmware | open **RadioFoundry / Open25** (DM-32) | open **RadioFoundry** (DM-32) | model of stock Baofeng **DM-32 `.032`** |
| RTOS | **FreeRTOS** | **FreeRTOS** | **µC/OS-III** |
| Reassembler | the **real** `dmrData.c` | the **real** `dmrData.c` | faithful model |
| Shows | the **write primitive** (OOB write) | **full chain** (write → fn-ptr hijack → code exec) | **full chain** (write → PC control → code exec) |
| Proof | host AddressSanitizer unit test | `qemu-system-cskyv2 -M dm32` end-to-end | `qemu-system-cskyv2 -M dm32` end-to-end |
| Needs hardware? | no | no | no |

The open RadioFoundry reassembler is actually the **fixed** version — it keeps the one
bounds check stock lacks. Each FreeRTOS artifact re-introduces that single missing check's
absence (compile-time gated, off by default) against *the latest open-source code*:
`freertos-patch/` isolates the write primitive under ASan; `freertos-qemu/` carries it
through to attacker code execution on a real FreeRTOS image. The retail radio runs
**µC/OS-III**, so the same chain is also shown on a µC/OS-III proxy using that RTOS's own
exploitation primitives (`OS_TCB.StkPtr` pivot, deferred-callback function pointers, no-NX
executable RAM). See [`docs/04-rtos-split.md`](docs/04-rtos-split.md).

One faithful difference is called out in both full-chain runs: in the open reassembler the
running offset `rxBytes` is a **separate** static, so the overflow is a **linear** write
into adjacent CPU-RAM, reaching an adjacent fn-ptr target — not the counter-self-hijack
arbitrary write-what-where the stock memory layout enables. The write primitive and the
control-flow hijack are identical; only the addressing differs.

## Layout

```
README.md                     <- you are here
docs/
  01-the-bug.md               the reassembler mistake: stock (buggy) vs open (fixed)
  02-freertos-write-primitive.md   the gated patch + host ASan proof
  03-ucos3-weaponization.md   write -> fn-ptr/StkPtr -> shellcode -> (shimmed) TX, in QEMU
  04-rtos-split.md            FreeRTOS vs uC/OS-III, and why it matters to exploitation
  05-mechanical-differences.md  ASCII memory maps: linear overflow (FreeRTOS) vs counter self-hijack (uC/OS-III)
freertos-patch/
  dmrData.c.diff              one-site, CONFIG_VULN_DEMO_REASSEMBLER-gated patch
  dmrDataVulnDemoTest.c       host PoC driving the real reassembler
freertos-qemu/                FreeRTOS CK803S full-chain (real reassembler) on QEMU -M dm32
  bsp/ src/ Makefile BUILD.md first-party glue (MIT)
  vendor/                     RadioFoundry FreeRTOS port + FreeRTOS-Kernel subset (MIT, see VENDOR.md)
  proofs/                     VULN (PWNED) and SAFE (rejected) run logs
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

**Full chain on FreeRTOS, real reassembler (no hardware):**
```bash
cd freertos-qemu    # self-contained (vendored MIT port+kernel); needs csky-elf + qemu-system-cskyv2
make CSKY_GCC=/path/to/csky-elf-gcc QEMU=/path/to/qemu-system-cskyv2 run        # VULN -> PWNED
make VULN=0 CSKY_GCC=... QEMU=... run                                           # SAFE -> rejected
```

**Full RCE on the µC/OS-III proxy (no hardware):**
```bash
cd ucos3-qemu       # supply vendor/ (see vendor/README.md) + csky-elf + qemu-system-cskyv2
make && make run    # prints the PWNED chain; 'timeout' kills QEMU -> Error 124 is expected
```

## Honesty / scope

- The host test proves the **write primitive** deterministically under ASan; it is not,
  by itself, RCE.
- The FreeRTOS QEMU run (`freertos-qemu/`) demonstrates the **complete chain on the open
  firmware's actual RTOS**, driving the **real** `dmrData.c`: the linear OOB write hijacks a
  deferred-callback function pointer a genuine FreeRTOS task then calls (PC + argument
  attacker-controlled). It is a linear overflow into an adjacent target, not the stock
  layout's counter-self-hijack arbitrary write (see the note above); the measured overflow
  distance is printed in the run.
- The µC/OS-III QEMU run demonstrates the **complete chain** (arbitrary write → control
  of a called function pointer → injected-shellcode execution under no-NX, plus an EPC
  oracle showing the saved return address is attacker-controlled) on a faithful model of
  the real SoC (C-SKY CK803S, µC/OS-III). It is a model, validated against the stock
  firmware's reversed structures (`ucos3-qemu/FIDELITY_AUDIT.md`), not the retail image.
- Transmitter "keying" in the QEMU run is a **shim** that counts/captures the TX key — no
  RF is produced. On-radio steps are attended-only and gated behind `HW_TX_ENABLE`.
