# Porting the µC/OS-III exploit harness to the real DM-32 radio

Goal (user's words): run the Open25 exploit bits on the stock radio's **native µC/OS-III**, on real
hardware, **with the same debug facilities we use now**, so the exploit can be tooled in an environment
close to the silicon rather than only in QEMU `-M dm32`.

> **SAFETY — attended only.** Flashing and running on the radio are physical/RF actions. Nothing in this
> file is to be executed unattended. Keying a transmitter is gated behind a build flag and must stay off
> during exploit development. Have the recovery path (below) ready *before* the first flash.

---

## 1. What already matches the real radio (verified in QEMU / from the RE)

The harness was built against the reversed stock, so most of the image is already radio-shaped:

| Area | Status | Evidence |
|------|--------|----------|
| CPU / ABI | ✅ CK803S, ABIv2, little-endian | `-mcpu=ck803`; context frame reversed from stock |
| **Flash boot header** | ✅ **byte-identical** | `app.bin[0..12]` = `DH_FLAG 0x0c646874`, entry `0x03001000`, magic `0x0f647874` — the stock boot contract (PORT_NOTES §boot) |
| XIP layout | ✅ `.text`/`.rodata` @`0x03001000`, `.data` LMA→IRAM VMA | `bsp/dm32.ld` |
| Vector table / VBR | ✅ VBR set in `startup.S` (cr1); fault vectors → spin = the stock `br .` lockup | PORT_NOTES §fault |
| Context switch | ✅ `OSCtxSw` as a plain function (no `trap`), 68-byte frame, `rte` via EPC/EPSR | reversed from stock `0x300225c` |
| Allocator model | ✅ segment bump (POOL/HEAP/NONE magics, offsets compile-asserted) | `src/heap/pool_heap.*` |
| **bug#1** (APRS) | ✅ `addAprsRecord` 80-byte sink, uncapped copy | `src/dmr/aprs.c` (stock `0x3061fdc`) |
| **bug#2** (DMR reasm) | ✅ uncapped counter @+0x384, 810-byte self-hijack | `src/dmr/reasm.c` (stock `0x3bfd4`) |
| Crash oracle | ✅ fault → EPC capture → faithful spin | `bsp/fault.S` + `BSP_FaultReport` |
| **Debug facilities** | ✅ request-driven serial command channel | `src/dmr/dbglink.c` — the µC/OS re-homing of Open25's `debuglink_cmd_playground` (`0x03037e40`) |

So the *exploit-relevant* firmware and the *debug tooling* are done and run today in QEMU. The port to
hardware is almost entirely **BSP peripheral bring-up**, which QEMU `-M dm32` stubs out.

### RE finding (2026-11-30): boot sequence, clock/PLL, and the modem API — reversed from the binary
Disassembly of the stock SPI-flash image `GD25080ETIG.BIN` (maps at XIP `0x03000000`, header byte-identical
to our image):
- **`_start` @`0x03001000`** sets PSR(cr0)/SP/VBR(cr1), copies `.data` flash→IRAM, zeros `.bss`, then calls
  `main`. **No clock/flash code here** — our `startup.S` already matches this 1:1. The boot ROM sets up SPI
  XIP (needed to fetch `_start` at all) and a base clock before this runs, and our image (same DH_FLAG
  entry) inherits that, exactly as the stock does.

**Correction to an earlier draft:** the firmware **does** program the PLL — just not in `_start`. The clock
init is a copied-to-IRAM routine at **VMA `0x12480` (flash `0x30043c8`)**. It escaped the first scan because
it builds the base with a shift, not a literal: `movi r3,0x88; lsli r3,r3,21` → **`r3 = 0x11000000`**.
Reversed register sequence against the clock manager @`0x11000000` (the `st.w` writes decode cleanly):

| write | meaning |
|-------|---------|
| `+0x30 = 4` | clock-source/divider select |
| `+0x10 = (read & 0xFF000000) \| maskA` | PLL config (maskA needs a clean decode) |
| `+0x24 \|= bit1` (bseti), `+0x28 = …` | enable / ratio |
| `+0x04 = config`, then **busy-wait bit30 = PLL lock**, then clear bits 2,3 | PLL enable + lock wait |
| `+0x2c = 0xFFFFFFFF` | clock-gate enable-all |
| `+0x3c &= ~0x3` | final gating |

This is reversed to register level; the two read-modify **masks (`+0x10`, `+0x04` config)** still need a
clean (Ghidra) decode before they can be trusted, so the sequence is **documented, not guessed into code**
(a wrong PLL value can't be validated here and could misclock the part). Serial-driven tooling runs fine on
the boot-ROM clock without it (the stock runs that way until `0x12480` executes); full-speed/RF timing needs
it. This supersedes the earlier "clock/PLL is boot-ROM-only / not a factor" note.

### Modem API (reversed — what the RX/TX shims map to on hardware)
HR-C7000 modem/sysreg base **`0x11000000`**; DMR Layer-2 slot block **@+0x400** (map verified against the
`HR_C7000-DM32.svd` and the QEMU `dm32_sysreg` model):

- **TX** — `BSP_ModemTxKey()` (bsp.c, `#ifdef HW`, armed only by `HW_TX_ENABLE`) writes **`LAYER2_TXRX_CTRL`
  (`0x11000408`) = `0x40`** (TX-originate), exactly as the stock does once a slot is established
  (`LAYER2_CONTROL +0x400` bit1 `tx_master`, `LAYER2_SLOTON +0x404` bit0 0→1, 30 ms slot machine, IRQ on
  **PIC source 30**, stock ISR **@0x2c42c** reads `STATUS +0x41c` and clears via the INTERP bit). `tx_shim.c`
  calls it on the HW build. The full originate setup belongs in the modem-driver port; the key itself is done.
- **RX** — decoded frames arrive on the modem interrupt (**PIC source 30**) and are handed to the same sinks
  the bugs live in. The decode **producers** are located: **APRS** in `0x305c000–0x305e400` (the suspected
  text decoder `0x0305e10c`) writes the staging struct **`0x3ed78`** (len@0, data@`0x3ed7a`) that
  `addAprsRecord` consumes at `0x3062e88` (gated by `[0x3e08c+0x11]`); **DMR LC fragments** are fed to the
  reassembler struct **`0x3bfd4`** from `0x301e000–0x301f000`. The remaining RX item is the exact OS
  primitive (sem/queue) between the modem ISR and the decode task — `RxShim_Pend()`'s real backing — findable
  by disassembling that task; the sinks and the trigger are already pinned down.

---

## 2. What must change for real hardware (the BSP)

Replace the QEMU-tuned `bsp/bsp.c` + `bsp/startup.S` peripheral assumptions with the radio's real init.
Everything in `src/` (parsers, bugs, shims, dbglink) stays **unchanged**.

1. **Clock / PLL init** — ✅ **resolved (not needed).** Boot-ROM-provided; the stock firmware does not
   program it (see RE finding above). `startup.S` is unchanged.
2. **Flash controller / XIP** — ✅ **resolved (not needed).** Boot-ROM-provided; the DH_FLAG header makes
   the boot ROM set up XIP and jump to `0x03001000`. Runtime *codeplug* flash I/O (the `0x04000000` SSI
   driver) is a separate, later concern only if the exploit needs to touch stored config.
3. **UART0 @ `0x14030000`** — ✅ **implemented** in `BSP_HwInit()`: DLAB baud program (DLL/DLH), 8N1,
   FIFO on. Our firmware owns the baud (`BSP_BAUD` = 115200, `BSP_PCLK_HZ` = 84 MHz → divisor 46); the
   host matches with `python3 host/dbglink.py --baud 115200`. If the real UART PCLK differs from 84 MHz,
   adjust `BSP_PCLK_HZ` alone (confirm by scope or by reading the DLL/DLH latch over the debuglink).
4. **GPIO power-hold** — ✅ **implemented** in `BSP_HwInit()`: replicates the observed stock boot (bank-B
   bits 0/1 → output, driven low) and **leaves recovery pins 43/51 as inputs**. ⚠️ the active-low polarity
   is not yet confirmed on silicon — verify before the first flash (wrong polarity could drop power).
5. **RF modem (HR-C7000 / FD6818) behind the shims** — 🟡 **RE'd; TX implemented, RX path identified.** TX
   key is **implemented**: `TxShim_KeyTx()` → `BSP_ModemTxKey()` writes `LAYER2_TXRX_CTRL` (`0x11000408`) =
   `0x40`, armed only by `HW_TX_ENABLE` (see §4 and the Modem API section). **RX path reversed:** the DMR data
   task is **`"task cds"`** (entry `0x0300e49c`, TCB `0x3a298`, created at `0x0301d1d8`); it takes decoded
   frames from the **HR-C7000 RXBUF MMIO `0x160004b0`** (reader near `0x0300d46c`), on the **modem interrupt
   (PIC source 30)**, and dispatches DMR → burst dispatcher `0x0302819c` → `0x03027c18` → reassembler
   `0x03024fd8`, and APRS → classify `0x03062e88` → `addAprsRecord`. **Blocking primitive confirmed dynamically**
   (booted the stock on `-M dm32`, read the live OS object): the cds task **blocks on `OSFlagPend`** against an
   event-flag group named **`"event"`** at `0x3a270` (live type magic `"FLAG"`); the modem RX path
   `OSFlagPost`s it when a frame is in the RXBUF. So on hardware **`RxShim_Pend()` = `OSFlagPend` on the
   `"event"` group** and the modem driver posts it (the testbed `OS_SEM` ring is the equivalent blocking wait).
   For development you do **not** need RF at all: the `dbglink` `INJECT_APRS`/`INJECT_DMR` commands feed the
   real parsers over serial.
6. **Display / keypad** — ⬜ optional for exploit work; stub or port last.

Structure: a single `bsp.c` / `startup.S` serves both targets; the hardware-only init is `BSP_HwInit()`
under `#ifdef HW`, enabled by `make HW=1`. The QEMU regression (`make run` / `make run-dbglink`) keeps
using the default BSP, so nothing hardware-specific can break it.

---

## 3. Debug facilities over the real link (no code change)

`host/dbglink.py` already speaks the full-duplex `A5 5A`/`5A A5` protocol over a socket. On hardware the
firmware side is identical; only the host transport changes — point the driver at the digirig serial
device instead of the QEMU TCP port:

```sh
# QEMU today:
python3 host/dbglink.py --port 7420 exploit
# real radio (after a pyserial shim, ~10 lines: swap socket for serial.Serial('/dev/tty.usbserial', 115200)):
python3 host/dbglink.py --dev /dev/tty.usbserial-XXXX exploit
```

This is exactly "the same debug facilities we use now" — `PEEK`/`POKE`/`INJECT_*`/`READ_CRASH`/
`REASM_STATE`/`REASM_ARBWRITE` — now against the µC/OS silicon.

---

## 4. TX safety gate

`tx_shim.c` must, on the hardware build, wrap the real key behind `#ifdef HW_TX_ENABLE` (default OFF).
Exploit development runs with it OFF: a triggered "TX" is captured/counted, never emitted. Only an
attended, deliberately-enabled build keys the radio, on a dummy load / in a shielded setup.

---

## 5. Flash + recovery procedure (attended)

1. **Back up** the current stock firmware first (full flash read via the stock CPS / SWD if available).
2. Build the hardware image: `make HW=1 app.bin` (carries the DH_FLAG header already).
3. Flash via the known-good path (the same flasher used for the RadioFoundry/Open25 image, or SWD).
4. **Recovery:** boot-mode input pins 43/51 (bank B bits 11/19) select recovery at the boot ROM
   (`0x030017d0`). Confirm the recovery key-combo / pin state that forces the bootloader **before**
   flashing, so a bad image is recoverable without opening the radio.
5. First boot: connect `host/dbglink.py --dev /dev/tty.usbserial-XXXX --baud 115200` and send `ping`;
   expect `UCOS-DBG1` (if the serial is garbled, the UART PCLK ≠ 84 MHz — adjust `BSP_PCLK_HZ`). Then `peek` known globals
   and diff against QEMU to confirm the static memory image matches (the same cross-check `emu/open25_boot.py`
   does for the Open25 build).

---

## 6. Open items (honest status)

- **Clock/PLL init** — reversed to register level (firmware routine @`0x12480`, base `0x11000000`); the two
  config masks (`+0x10`, `+0x04`) need a clean Ghidra decode before coding it. Documented, not guessed (§1).
  Not needed for serial-driven tooling (boot-ROM clock suffices); needed for full-speed/RF timing.
- **Flash-XIP** — boot-ROM-provided (the `0x04000000` SSI writes are all the runtime codeplug driver, not XIP
  setup); not a blocker.
- **GPIO power-hold polarity unconfirmed** — `BSP_HwInit()` replicates the observed boot (drive bank-B
  bits 0/1 low), but whether that is the power-hold and its polarity is not silicon-verified. **Verify
  before the first flash** — this is now the main risk at power-on.
- **UART PCLK assumed 84 MHz** — the baud divisor (46) assumes the UART clock equals the timer APB. If
  the first-boot serial is garbled, this is why; adjust `BSP_PCLK_HZ`.
- **Modem glue** — TX key done (`BSP_ModemTxKey`, HW_TX_ENABLE-gated); RX producers + IRQ-30 trigger RE'd;
  remaining: the OS primitive backing `RxShim_Pend()`, and the PLL masks above. Not needed for serial-driven
  (`dbglink` INJECT) tooling.
- **Flash packaging beyond the DH_FLAG header** (if the stock bootloader also checks a CRC/signature) is
  unconfirmed — verify against the bootloader before trusting the flash step.
- Display/keypad unported (cosmetic for this work).

### Net: the modem/boot/clock paths are now reversed from the binary, not guessed. A first hardware boot
### for **serial-driven tooling** is gated on attended checks only — GPIO power-hold polarity + the flash
### signature check — and runs on the boot-ROM clock. **Full-speed/RF** additionally needs the two PLL
### config masks decoded (§1) and the RX OS-primitive wired; the TX key is already done.
