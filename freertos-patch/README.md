# freertos-patch — the write primitive vs the latest open code

This half demonstrates the out-of-bounds **write primitive** against the current
open-source **RadioFoundry / Open25** (DM-32) reassembler, which runs **FreeRTOS**. It is
a host AddressSanitizer proof — no radio, no RF. For the full story see
[`../docs/02-freertos-write-primitive.md`](../docs/02-freertos-write-primitive.md).

## Files

- `dmrData.c.diff` — a one-site, `CONFIG_VULN_DEMO_REASSEMBLER`-gated patch to
  `core/dmr/dmrData.c` (unconfirmed-data path in `dmrDataRxBurst`). **Off by default**; a
  normal build and all existing tests are unchanged. When enabled it removes exactly the
  `(rxBytes + len) > DMR_DATA_MAX_PACKET` bounds check that the shipping code has and stock
  firmware lacks — reinstating the stock bug. It is a labeled, opt-in switch, not a
  silently-vulnerable change. This is **not** meant as a real upstream pull request; it is
  written so it *applies cleanly against the latest code* as a study artifact.
- `dmrDataVulnDemoTest.c` — a host unit test that drives the real `dmrDataRxBurst()` with a
  forged over-length block train and asserts the two outcomes.

## Apply + build

Against a RadioFoundry / Open25 checkout (the diff uses `a/`,`b/` paths rooted at the repo):
```bash
git apply /path/to/dmrData.c.diff            # or: patch -p1 < dmrData.c.diff
cp dmrDataVulnDemoTest.c tests/host/
cd tests/host
CORE=../../core; ROOT=../..
CF="-std=gnu99 -Wall -Wextra -Wno-unused-parameter -g -I$CORE -I$ROOT/drivers -D__attribute__(x)="
SAN="-fsanitize=address,undefined -fno-omit-frame-pointer"
SRC="dmrDataVulnDemoTest.c $CORE/dmr/dmrData.c $CORE/hotspot/dmrDataFrame.c $CORE/dmr/fec/dmrFec.c"
clang $CF $SAN                                  -o vd_safe $SRC && ./vd_safe
clang $CF $SAN -DCONFIG_VULN_DEMO_REASSEMBLER=1 -o vd_vuln $SRC && ./vd_vuln
```

Optional `tests/host/Makefile` targets:
```make
TESTS += dmrDataVulnDemoTest
dmrDataVulnDemoTest: dmrDataVulnDemoTest.c $(DATA) $(FRAME) $(CORE)/dmr/dmrData.h
	$(CC) $(CFLAGS) -o $@ dmrDataVulnDemoTest.c $(DATA) $(FRAME)
dmrDataVulnDemoTestVuln: dmrDataVulnDemoTest.c $(DATA) $(FRAME) $(CORE)/dmr/dmrData.h
	$(CC) $(CFLAGS) -DCONFIG_VULN_DEMO_REASSEMBLER=1 -o $@ dmrDataVulnDemoTest.c $(DATA) $(FRAME)
```
(`dmrDataVulnDemoTestVuln` is intentionally NOT added to `TESTS` — it is meant to abort.)

## Expected output

- SAFE: `PASS: SAFE build rejected the overflowing block 26 with RX_ERROR; no OOB write.`
- VULN: `AddressSanitizer: global-buffer-overflow ... WRITE of size 24 ... in dmrDataRxBurst`

Both are captured verbatim in [`../proofs/`](../proofs/).
