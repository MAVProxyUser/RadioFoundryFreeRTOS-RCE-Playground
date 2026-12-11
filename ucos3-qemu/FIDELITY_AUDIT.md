# µC/OS-III testbed — 1:1 fidelity audit + OTA RX status (2026-11-30)

Authorized coordinated-disclosure research on the owner's own DM-32UV. Conducted/attenuated RF only.
This supersedes the earlier draft (see git history); it folds in everything learned bringing the modded
image up on real hardware and receiving real off-air DMR.

## TL;DR
- The testbed is **byte-for-byte faithful at the exploit/RAM level** (HR-C7000 power-on register set,
  FD6818 tables, sync words, LAYER2 restart sequence, RX_TYPE_INFO decode, the pinned structs at the stock
  addresses). Verified by a full source diff vs Open25/RadioFoundry (the reference).
- Real off-air DMR now **reaches the exploit parser on the modded image**: HackRF → FD6818 → HR-C7000
  deframe → cds parser. A confirmed 127-block data frame deframes to **38 data bursts fed to the parser**.
- The one fidelity gap that actually blocked RX was **the per-slot RX re-arm** (not the clock): the
  reference re-writes `LAYER2_TXRX_CTRL=TXRX_RX` every timeslot tick (`rx_tick`), the testbed wrote it once.
  Adding it took deframe from ~1 burst to 38. **No risky PLL reprogram was needed.**

## The proven OTA recipe (was the real blocker all along)
The earlier "RX doesn't work" was a **test-signal** problem, not firmware. The known-good RadioFoundry
firmware *also* failed to decode `dmr_dmo_140.cu8` / `fire_corrected` output. The validated recipe is
`hackrf/dmr_tx/tx_crash.py`:
- `devs_to_iq_c4fm` (RRC a=0.2, integer sps, **fs=2_001_600**), **+1750 Hz** carrier offset, **288-sym
  preamble**, **156-sym TDMA gaps**, confirmed-retry. 145.525 MHz.
- `tx_crash.py benign --radio hackrf --confirm` -> RadioFoundry `rx_bursts 0->6, rx_headers 0->1, rx_blocks
  0->5`. The modded testbed on the same signal: `deframe=62, data_bursts/fed=3`.
- `tx_crash.py dos --radio hackrf --confirm` (confirmed 127-block) -> RadioFoundry `rx_blocks 0->62`; the
  testbed, after the re-arm fix, `data_bursts/fed 0->38`.
- NB: the HackRF must be cabled to the Baofeng (not the bladeRF); earlier shots went into the bladeRF.

## Fidelity findings (testbed vs reference), ranked
**Faithful / 1:1 (verified):** FD6818 init/post_init/fm/dmr tables + band table + set_freq order + RSSI/
noise math + 3-wire bus framing; the entire HR-C7000 power-on register set (14 codec writes, 10 sync words
+ bit31 enables, CRC/RS masks, THRESHOLD=0x0978786F, SYS_INTERP_MASK=0x1187F, RF_RECV_DELAY, IF freqs);
chip_rx_restart LAYER2 sequence; RX_TYPE_INFO decode + burst-length table; the register/buffer offset map
(RX_RAM 0x160004B0, struct 0x3bfd4, defcb slot 0x3e174); the PTB15/PTB14 DMR audio route; CLK_MGR_GATES.

**Gaps:**
1. **Per-slot RX re-arm - FIXED.** Was: TXRX written once. Now: re-write `LAYER2_TXRX_CTRL=0x40` on each
   SYS_INTERP_LIST bit0/1 timeslot tick (`bsp/hrc_rx.c`). This was the RX blocker.
2. **Clock/flash bring-up - present, NOT the RX blocker.** RFOUNDRY build skips BSP_ClockInit (inherits the
   loader clock): no PLL reprogram (reads 0x04=0 vs 0xc0000000, 0x10=0x12 vs 0xb1040712, 0x28=0x06 vs
   0x00070006), no quad-flash/cache (runs ~6x slower from flash). The modem DSP still deframes fine once
   re-armed, so this is a speed/fidelity gap, not functional. The safe fix is the park-on-oscillator
   reclock flow (clock.c soc_clock+bpll_program) run from RAM - deferred (CPU-clock reprogram = brick risk
   while unattended; recoverable only via update mode).
3. **Single RF variant.** No `fd6818_detect`/set-up-B; dead on a newer-section radio (this unit is the
   default section, so fine here).
4. **No continuous slot state machine / no LATE_LC/SHORT_LC/voice capture / no ref-trim.** Data/LC-exploit
   scope; not needed for the primitives.

## OTA exploit-primitive rework - status
Goal: drive bug#1 (addAprsRecord overflow) and bug#2 (reassembler OOB) from real off-air frames into the
instrumented image (which has the dbglink PEEK oracle the stock radio lacks).
- **DONE:** real deframed bursts feed the cds parser (`g_rx_fed`), 38 from one confirmed frame.
- **NOT yet firing bug#2 OOB.** Remaining, well-characterized:
  a. The DMR **data header** burst doesn't deframe (rx_headers=0 even on RadioFoundry -> reassembly never
     starts; blocks counted `rx_blocks_stale`). Needs the header received to open the sequence.
  b. `Reasm_Dispatch` keys new-sequence detect off `seq` (cds derives `seq=data[0]`, which varies per real
     block) -> it resets each block instead of accumulating. The shim fed a *constant* data[0]=0x10, so it
     accumulated; real blocks need a **constant per-packet seq** (the DMR packet identity) with the block
     number driving the offset. The counter stayed 0x0c (one block) instead of marching to 810.
  c. **Block stride / loss:** real rate-1/2 blocks extract as 12 B here; the counter field sits at offset
     810 (= block 81 x 10 B in the stock) - stride and the ~46% deframe rate both need settling to land the
     write on the counter in a single packet.
These are DMR confirmed-data protocol-layer items (header, DBSN sequencing, block stride), separate from
the reassembler OOB primitive itself (which is 1:1 and proven in QEMU / via the host-inject shim).

## Infrastructure proven this session
- **At-will reflash both ways, no user:** `flash_self.py` (via the testbed's own dbglink) and
  `stubtool.py --rfoundry-enter` (via a running RadioFoundry). Flip testbed<->RadioFoundry freely.
- RadioFoundry `classic-rxmon` (`open25/.../build/classic-rxmon/rfoundry_dm32.bin`) is the reference
  receiver + register oracle (`rfoundry_debug.py peek`, `view --section dmr_data_stats`, `radio mode dmr`).
