# µC/OS-III CK803S exploitation testbed

A **µC/OS-III** base on the **C-SKY CK803S**, running under `qemu-system-cskyv2 -M dm32`, built to be as
close as possible to the stock **Baofeng DM-32** (DM32.01.01.032 / DP570UV) firmware for authorized
memory-corruption / exploitation research on the owner's own equipment.

**Why µC/OS-III (not the FreeRTOS Open25 playground):** the stock radio runs **Micrium µC/OS-III**. Matching the
RTOS gives faithful **task-stack geometry, OS_TCB layout, context-switch frame, register use, and allocation
behavior** — the things an exploit depends on. Fidelity goals (tracked in `PORT_NOTES.md`):
- Context-switch frame reversed 1:1 from the stock radio (68-byte frame: `r0-r13`@0, `r15`@0x38, `PSR`@0x3C, `PC`@0x40; `EPSR=cr2`, `EPC=cr4`).
- OS_TCB layout: **`StkPtr`@0x00 matches the stock** (the exploit-critical field). `NamePtr` lands at
  0x0C in the pinned open-source uC/OS-III vs the stock's 0x34 (a version/field-order difference, not
  faked — see `PORT_NOTES.md`). For byte-exact offsets past StkPtr, the stock image is the reference.
- Heap/allocator: the stock uses a **segment-based BUMP allocator** (uC/LIB `Mem_Seg` design; magics
  POOL/HEAP/NONE tag the segment descriptor), NOT a free-list `Mem_Pool`/BadAlloc heap. The testbed models
  it 1:1 (reversed descriptor offsets, bump alloc, no inline headers, no per-block free). Honest
  consequence: no glibc-style unlink primitive exists here -- see the exploitability verdict in `PORT_NOTES.md`.
- C-SKY ABIv2 register conventions (r0-r3 args, r4-r11 callee-saved, r14=sp, r15=lr).

NOT a goal: matching the stock's exact app addresses (the task set/sizes are ours). For byte-exact stock
addresses, use the stock image itself.

## Build & run
```sh
vendor/fetch.sh          # clone the pinned Apache-2.0 Micrium sources (once)
make run                 # build the flash image and boot it in QEMU (-M dm32)
```
Toolchain: `csky-elf-gcc` (`-mcpu=ck803`). QEMU: the dm32uv-qemu build of `qemu-system-cskyv2`.

## Layout
- `bsp/`      startup (flash boot: DH_FLAG header + entry word), linker script, board init (UART/timer/PIC).
- `src/port/` the C-SKY µC/OS-III port (`os_cpu_*`) + uC-CPU C-SKY layer.
- `src/`      app + configs (`os_cfg*.h`, `cpu_cfg.h`, `lib_cfg.h`), test cases.
- `vendor/`   Apache-2.0 Micrium sources (fetched by `fetch.sh`, not committed).

## License
Our code: see repo. Vendored Micrium sources are Apache-2.0 (see their own NOTICE/LICENSE after `fetch.sh`).
