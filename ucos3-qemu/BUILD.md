# Building and running the µC/OS-III CK803S testbed

Three external prerequisites (none redistributed here):

### 1. C-SKY (CK803) GCC toolchain
A `csky-elf-` bare-metal GCC (tested: GCC 14.3.0). Put `csky-elf-gcc` etc. on `PATH`, or
pass a full prefix:
```bash
make CSKY_PREFIX=/opt/csky-elf/bin/csky-elf-
```
Toolchains are published by T-Head / the C-SKY project.

### 2. `qemu-system-cskyv2` (C-SKY QEMU fork)
The mainline QEMU has no `-M dm32` C-SKY machine; use the C-SKY/T-Head QEMU fork and apply
the small patch in [`qemu_patches/`](qemu_patches/) so an access to unassigned address
space raises a CPU access fault (this is what makes the bug #1 crash oracle report a real
fault instead of silently reading zeroes). Then:
```bash
make QEMU=/path/to/qemu-system-cskyv2 QBIOS=/path/to/qemu/pc-bios run
```

### 3. µC/OS-III + uC-CPU + uC-LIB sources
Drop them under `vendor/` as described in [`vendor/README.md`](vendor/README.md). They are
the Weston Embedded / Micrium open-source release; this repo keeps a clean no-blob posture
and does not vendor them.

## Build / run

```bash
make            # -> app.elf, app.bin  (default: self-contained scripted demo)
make run        # qemu-system-cskyv2 -M dm32 ... ; 'timeout 10' kills QEMU -> Error 124 is EXPECTED
```

The expected console output is captured verbatim in
[`../proofs/ucos3-qemu-run.log`](../proofs/ucos3-qemu-run.log).

## Build variants (Makefile flags)

| Flag | Effect |
|---|---|
| *(none)* | scripted demo image for QEMU `-M dm32` (default) |
| `DBGLINK=1` | interactive image: host (`host/dbglink.py`) drives the bugs over a UART command channel instead of the scripted task |
| `RFOUNDRY=1` | relink for the real radio behind the Baofeng bootloader (app base `0x0300C000`) |
| `HW=1` | real-radio early-init (UART baud + boot GPIO); image carries the stock flash header |
| `HW_TX=1` | **arms the real transmitter** — attended, shielded/dummy-load only; never during development |

> `HW*`/`RFOUNDRY` builds are for a bench with the operator present. The default and the
> proofs in this repo are emulator-only and transmit nothing.
