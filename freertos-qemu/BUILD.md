# FreeRTOS CK803S full-chain demo (QEMU `-M dm32`)

End-to-end proof, on **FreeRTOS**, of the DMR data-reassembler out-of-bounds
write (CWE-787 → CWE-123) weaponized into attacker-controlled code execution —
the FreeRTOS twin of the µC/OS-III chain in [`../ucos3-qemu/`](../ucos3-qemu/),
driving the **real** RadioFoundry reassembler (`src/dmr/dmrData.c`) rather than a
model.

## What it proves

1. A genuine FreeRTOS task services a deferred-callback object `g_defcb`
   (fn-ptr + arg) — the FreeRTOS analogue of the µC/OS-III `g_defcb` the stock
   DM-32 chain hijacks.
2. The real reassembler is fed an oversized train of rate-1/2 DMR data blocks.
   Its running offset `rxBytes` is never bounded against the 612-byte buffer, so
   `memcpy(&dmrDataRxPacket.data[rxBytes], …)` walks off the end — **WHERE** =
   Σ(block length) (attacker-chosen), **WHAT** = block payload (attacker-chosen).
3. The walk is aimed so the overflowing block writes `&shellcode` onto
   `g_defcb.fn` and an attacker value onto `g_defcb.arg`.
4. The dispatch task calls `g_defcb.fn(g_defcb.arg)` → attacker code runs with
   **PC and the first argument both attacker-controlled**.

The attack is unauthenticated and needs no pairing — a transmitter merely
on-channel. No RF anywhere in this harness: the only "sensitive action" is a
shimmed TX-key that prints.

### Honest difference from the stock bug
In the open reassembler `rxBytes` is a **separate** static, so the overflow is a
**linear** write into adjacent CPU-RAM — it cannot self-hijack its own offset
counter into a true arbitrary write-what-where the way the stock memory layout
does (see [`../ucos3-qemu/`](../ucos3-qemu/) for the counter-self-hijack variant).
We therefore place the target adjacent and reach it linearly. The **write
primitive and the fn-ptr hijack are identical**; only the addressing is linear
rather than arbitrary. The demo prints the measured overflow distance `D` so the
mechanics are inspectable.

## Build & run

Requires a C-SKY ABIv2 bare-metal GCC (`csky-elf-gcc`) and a
`qemu-system-cskyv2` with the `dm32` machine. Both are located via env vars so
this tree holds no absolute paths:

```bash
# VULN build (stock bug restored) — the default
make CSKY_GCC=/path/to/csky-elf-gcc QEMU=/path/to/qemu-system-cskyv2 run

# SAFE build (shipping bounds guard present) — the same train is rejected
make VULN=0 CSKY_GCC=/path/to/csky-elf-gcc QEMU=/path/to/qemu-system-cskyv2 run

# EPC/PC-control proof: the overflow writes an ARBITRARY attacker PC onto the
# hijacked fn-ptr; the task's call faults there and the oracle reports EPC == it
make EPC=1 CSKY_GCC=/path/to/csky-elf-gcc QEMU=/path/to/qemu-system-cskyv2 run
```

### PC-control (EPC) proof — `proofs/freertos-qemu-epc.log`

Same chain, but instead of a valid `&shellcode`, the overflow writes an arbitrary
attacker-chosen address (`0x77767574`) onto `g_defcb.fn`. When the dispatch task
calls it, control transfers to that address, the CPU faults fetching there, and
the fault oracle reports `EPC == 0x77767574` — i.e. **PC is whatever the attacker
writes**. This is the FreeRTOS analogue of the µC/OS-III `bug#1` EPC proof (same
injected value), and uses the same fault-capture oracle (`bsp/bsp.c:hrc_fault`):

```
[dispatch] g_defcb.fn CHANGED under me: 0x77767574  (was benign 0x03004678)
########## CPU FAULT (crash-capture oracle) ##########
  vec=0x00000002  (1=misalign 2=access 3=divz 4=illegal 5=priv)
  EPC=0x77767574  <- faulting PC = value that landed on the saved return address
```

(`QBIOS=/path/to/qemu/pc-bios` if your QEMU needs `-L`. The demo loops forever;
`make run` wraps it in `timeout 12`, so exit code 124 is expected.)

## Expected output

VULN build (`proofs/freertos-qemu-vuln.log`):

```
[attack] linear overflow distance D = 612 bytes past data[0] -> ~25 blocks
[dispatch] g_defcb.fn CHANGED under me: 0x0300467c  (was benign 0x03004678)
>>> PWNED: attacker code executing under FreeRTOS via hijacked fn-ptr
[RESULT] FULL CHAIN VERIFIED: real reassembler OOB write -> fn-ptr hijack -> attacker code under FreeRTOS.
```

SAFE build (`proofs/freertos-qemu-safe.log`): `g_defcb.fn` stays benign, the
chain does not fire — the single `(rxBytes + len) > DMR_DATA_MAX_PACKET` bound
(see [`../freertos-patch/`](../freertos-patch/)) is the entire fix.

## Layout

| path | origin / license |
|---|---|
| `bsp/`, `src/config.h`, `src/platform.h`, `src/FreeRTOSConfig.h`, `src/main.c`, `Makefile` | first-party demo glue (MIT) |
| `vendor/port/` | RadioFoundry FreeRTOS CK803S port (MIT) |
| `vendor/freertos-kernel/` | FreeRTOS-Kernel subset (MIT, Amazon.com) |
| `src/dmr/dmrData.{c,h}` | RadioFoundry reassembler (MIT) with the gated vuln from `../freertos-patch/` |

See `VENDOR.md` for provenance and the pinned RadioFoundry commit.
