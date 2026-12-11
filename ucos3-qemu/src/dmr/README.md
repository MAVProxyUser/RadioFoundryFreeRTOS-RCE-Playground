# DM-32 exploit harness on µC/OS-III

An Open25-style DMR/APRS exploit harness re-homed on the stock radio's **native µC/OS-III** (the CK803S
testbed), so bug#1 (APRS) and bug#2 (DMR frame reassembly) can be developed and tooled in an environment
that matches the real firmware's RTOS, context frame, stack geometry, allocator, and fault behavior —
rather than the FreeRTOS Open25 playground.

## Architecture — the RF boundary is the only shim

```
   (attacker / test)                     (real radio: the modem driver)
   RxShim_Inject() ----\                         RF -> HR-C7000 -> decode
                        v                                 |
                   [ RX shim ]  <==== swap here ====>  [ modem RX driver ]
                        |  OS_SEM
                        v
                  cds data task  (cds_task.c)   <-- same task, same dispatch, on both
                   /          \
              RX_APRS        RX_DMR_LC
                 |               |
          aprs.c (bug#1)   reasm.c (bug#2)
          addAprsRecord    uncapped counter
                 \               /
                  hmem.c (the one byte memcpy == stock 0x2b338)
                        |
                  [ TX shim ]  <==== swap here ====>  [ modem TX driver ]
                   TxShim_KeyTx() (captured)                 real TX key
```

Everything between the two shims — the `cds` task, the parsers, the copy primitive, the bug — is
**identical** to what would run on the radio. The parser code cannot tell it is in QEMU. A real-radio
port replaces only `rx_shim.c` / `tx_shim.c` with the modem driver glue.

## Files
- `rx_shim.{c,h}` — inject decoded frames; `cds` pends on an OS_SEM. (= the modem RX path)
- `tx_shim.{c,h}` — capture transmit attempts / TX keys. (= the modem TX path)
- `hmem.{c,h}`   — the single byte memcpy (no null-stop, no bound), faithful to stock `0x2b338`.
- `aprs.{c,h}`   — **bug#1**: staging `{u16 len@0, data@+2}` (stock `0x3ed78`/`0x3ed7a`), the
  clamp-free classifier (enable-flag gate), and `addAprsRecord` (80-byte stack sink, saved r15 above it).
- `reasm.{c,h}`  — **bug#2**: struct with `buffer@+90`, uncapped `counter@+0x384`, `max@+0x38a` at the
  exact stock offsets (compile-asserted); accumulation + direct-offset OOB paths; 810-byte self-hijack.
- `cds_task.{c,h}` — the `cds` data task: pend on RX, dispatch APRS→bug#1 / DMR-LC→bug#2.
- `defcb.{c,h}` — the deferred-callback sink (fn-ptr `@0x3e174`, drained by the event-flag task
  `@0x03054b7c` via `0x03032aa0`); bug#2's arbitrary write overwrites the fn-ptr → control-flow hijack
  from a pure memory write, no overflow.
- `shellcode.S` — a 6-byte assembled CK803 payload (`movi r1,0x5c; st.w r1,(r0,0); rts`) used by the
  ret2shellcode demo. **Assembled, not hand-encoded** — the opcodes are exactly what the toolchain emits.

Debug facilities (in `bsp/`): `fault.S` + `BSP_FaultReport` = a crash-capture oracle (any CPU fault
reports EPC = the value that landed on the saved return address, then spins — the stock's `br .` lockup);
`app.c` `Pwned()`/`Pwned2()` = ret2func targets proving control-flow hijack.

The crash oracle depends on a QEMU accuracy fix (`qemu_patches/`): the CSKY target now implements
`do_transaction_failed`, so a wild instruction fetch to unmapped memory raises the access-error exception
(vec 2) exactly like real CK803 — the oracle then reports `EPC` = the wild PC (e.g. `0x5b5a5958`).

### Interactive command channel (`dbglink.c` + `../../host/dbglink.py`)
`dbglink.c` is a request-driven command channel over the BSP UART — the µC/OS-III analogue of the stock
instrumented-testbed's debuglink (cmd 0x25). An external host (`host/dbglink.py`) drives the bugs
**interactively** instead of the scripted `AppAttackTask`: inject RX frames, fire either bug, peek/poke
memory, read the crash record / TX capture / reassembler state. This is the "same debug facilities we use
now", re-homed on the native RTOS so the exploit can be tooled close to its real environment.

Build + run the interactive image, then drive it:
```sh
make run-dbglink                 # builds DBGLINK=1, boots QEMU, UART on tcp://127.0.0.1:7420
python3 host/dbglink.py ping
python3 host/dbglink.py reasm-state
python3 host/dbglink.py exploit  # full bug#2 (self-hijack -> arb-write) + bug#1 (-> hard lock) walkthrough
```
The channel is full-duplex over one serial line, exactly like the digirig on the real radio — on a
real-radio port, `host/dbglink.py` points at the radio's serial port instead of the QEMU TCP chardev,
with the firmware side unchanged. Protocol: `A5 5A CMD LEN(2) PAYLOAD CKSUM` (request) / `5A A5 CMD STATUS
LEN(2) PAYLOAD CKSUM` (response); the host scans for the `5A A5` magic and prints interleaved firmware
log lines (boot banner, crash oracle) as `fw| …`.

## Firing the bugs (see `app.c` `AppAttackTask`)
- **bug#1 (control-flow hijack):** inject an `RX_APRS` record longer than the buffer→r15 distance (~96 in
  the testbed since the record-array model grew the frame; 116 on the stock). Spray the chosen PC across the overflow region → `addAprsRecord` returns
  into it. The demo sprays `&Pwned` → `Pwned()` runs and keys the (shimmed) TX.
- **bug#2 (arbitrary write):** inject enough `RX_DMR_LC` fragments (burst 7/8/10) that the uncapped
  `counter` marches past the 810-byte buffer and overwrites itself; after that the counter is
  attacker-controlled and the next write targets `buffer + counter` = anywhere. The demo lands `0xdeadbeef`
  in the counter.
- **bug#2 → ret2func:** use the arbitrary write to overwrite `g_defcb.fn` with `&Pwned2`; the drain task
  calls it (control-flow hijack, no overflow) and it keys the shimmed TX.
- **bug#2 → ret2shellcode (full ACRE):** use the arbitrary write TWICE — first to plant the 6-byte
  `shellcode.S` payload into an executable RAM scratch buffer, then to repoint `g_defcb.fn` at that buffer.
  The drain executes attacker-delivered code (confirmed: it writes `0x5c` to a marker word). This is the
  no-NX property (nommu → all RAM executable, proven by `AppExecProbe`) weaponized — mirrors the stock's
  `lc_shellcode.py` (plant at a scratch address + overwrite a fn-ptr).

## Porting to the real radio (intent: same harness, same debug, native environment)
Reusable as-is: the µC/OS-III core + C-SKY port, the parsers, the exploit logic, the crash-capture oracle.
To run on the DM-32 hardware:
1. **BSP**: replace the QEMU `-M dm32` BSP with the real peripheral init (clocks, FD6818 RF transceiver,
   display, keypad, flash). Keep UART0 for the debug channel (the digirig/serial is the oracle output).
2. **RX shim → modem driver**: back `RxShim_Pend()` with the HR-C7000 decoded-frame path so real received
   DMR/APRS frames drive the same `cds` dispatch. For controlled injection without RF, the `dbglink`
   command channel is already that path — `INJECT_APRS` / `INJECT_DMR` push frames straight into the real
   parsers over the serial line (the radio-side analogue of the instrumented-testbed debuglink cmd 0x25).
3. **TX shim → modem driver**: back `TxShim_KeyTx()` with the real LAYER2_TXRX_CTRL key — GATED behind a
   build flag so exploit development never keys a real transmitter unless explicitly enabled.
4. **Flash image**: the build already emits a DH_FLAG-headered flash image (boots on `-M dm32`); for the
   radio it must be packaged/signed per the stock bootloader's expectations (NOT yet done; needs the
   bootloader contract + is a flashing risk — do not flash unattended).
NOTE: running on hardware is a physical/RF action; keep it behind explicit, attended enablement.
```
