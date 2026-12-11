# Flashing the µC/OS port onto a real DM-32 / Open25 radio

> **Correction:** an earlier draft of this file wrongly said "there is no DM-32/Open25 flasher in this
> project." That was wrong. The flasher exists and has been used many times:
> - **Bootloader jump over serial:** `rfoundry_debug.py reboot --rom-dfu` (or `radio_ctl.py reboot`) resets
>   the running firmware into the Baofeng bootloader / DFU over the debuglink serial.
> - **Flash tool:** `open25/build/upstream/tools/dm32_migrate.py flash --image <img>` — writes the image
>   **through the Baofeng bootloader** (`cps.write_image`), leaving the bootloader at `0x03000000–0x0300BFFF`
>   intact (= the recovery path). The browser **Flasher v3** (kd8zmm.com/open25-dm32) is the GUI equivalent.

## The one real blocker: image format/layout
The serial flasher writes the **RadioFoundry image format** (`rfoundry_dm32_codec.bin` — the app **raw from
XIP base `0x0300c000`**, with the AMBE codec merged), into the app region via the Baofeng bootloader. It does
**not** write the bootloader region, so it cannot take a full-flash stock-layout image.

Our port is currently built **stock-layout** (header `0x03000000`, app `0x03001000`). To flash it through the
established serial route it must be **repackaged to the RadioFoundry app layout**:
1. **Relink** the port to FLASH base `0x0300c000` (the Open25 app base) with the RadioFoundry app entry
   format (matching `open25/build/upstream` board `dm32`'s linker/entry — no DH_FLAG header; the bootloader
   jumps to the app's entry).
2. Produce the raw `.bin` from `0x0300c000`.
3. Flash: `dm32_migrate.py flash --image ucos_port_rfoundry.bin [--stock-image]` (`--stock-image` skips the
   codec check; our data-bug port needs no vocoder). The pinned **RAM** structures (`0x3a270`, `0x3bfd4`,
   `0x3e174`, `0x3ed78`, baseband `0x16000000`) are RAM and are unaffected by the flash base change.

(A full-flash replacement at SPI `0x0` — our current stock-layout image — is only possible with an external
SPI programmer, not the serial bootloader route, and would overwrite the recovery bootloader. Not recommended
given the serial route exists.)

## Boot test once flashed
Build the port `HW=1 DBGLINK=1` (PLL init + UART + GPIO, waits for serial, no auto-crash), repackaged per
above. After flashing + power-on:
`python3 ucos3_playground/host/dbglink.py --dev <port> --baud 115200 ping` → **`UCOS-DBG1`** = it booted and
runs on the radio. (Note: the dbglink protocol here is the simple A5 5A framing; the RadioFoundry debuglink
uses CRC16 framing — see `playground/host/itl.py` — so the port's own `dbglink.py` is the matching client.)

## Risks (lower than a full-flash, but real)
- Recoverable: the Baofeng bootloader is left intact; a bad app re-flashes via the same route (or restore the
  original `GD25080ETIG.BIN` / `dm32uv_restore_point_2026-11-26.bin`).
- GPIO power-hold polarity is RE-grounded but not scope-verified; clock init is captured live but not scoped.

## Status: relink DONE + boot-verified
- **Relinked** to the RadioFoundry app layout: `bsp/dm32_rfoundry.ld` (FLASH origin `0x0300C000`, no DH_FLAG
  header, `_start` first; RAM capped below the codec window; the stock-pinned RAM structs unchanged). Build
  with `make RFOUNDRY=1 HW=1 DBGLINK=1`. Output: **`ucos_port_rfoundry.bin`** (22,784 B).
- **Boot-verified in QEMU** via the Baofeng-bootloader-style entry (loaded at `0x0300C000`, PC set there):
  `dbglink ping` → **`UCOS-DBG1`**, `peek 0x3a270` → **`FLAG`**. So it boots and runs from `0x0300C000`.

## Flashing it (rfoundry CLI; radio on `/dev/cu.usbserial-83120`)
The CLI is `python3 -m rfoundry` (run from `open25/build/upstream/tools/rfoundry`). The flash command wants
the image **plus a `.json` manifest** (`rfoundry-release/1`: board `dm32`, image size/sha256,
`ranges=[{addr 0x0300C000, size 22784}]`, the dm32 `sectors`, and `codec {included:false, …, keep_supported}`).
The dm32 sector map + codec profile are in `rfoundry/boards.py`; `--codec keep` leaves the radio's codec
untouched (our data-bug port needs no vocoder — "FM only" is fine). **Always `--dry-run` first** (prints the
sectors it would erase/write, touches nothing; `verify()` refuses an unsafe manifest):

```
python3 -m rfoundry flash ucos_port_rfoundry.bin --board dm32 --route auto --codec keep \
    --stock <GD25080ETIG.BIN> --port /dev/cu.usbserial-83120 --dry-run
```

Then drop `--dry-run` (add `-y`) for the real write. Recovery stays intact (Baofeng bootloader untouched;
re-flash RadioFoundry or the stock dump). Image sha256: `d8cbb94256bc787c514bea444cf20d1dacce02d746de847b08a549e3934167b0`.
