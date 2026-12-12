# 02 — The write primitive, proven on the latest open code (FreeRTOS)

Goal: show the out-of-bounds write on *the current open-source RadioFoundry reassembler*,
with no hardware, as a deterministic AddressSanitizer failure.

## The patch (`freertos-patch/dmrData.c.diff`)

A single-site, compile-time-gated change to `core/dmr/dmrData.c` (the unconfirmed-data
path in `dmrDataRxBurst`). It is **off by default** (`#if CONFIG_VULN_DEMO_REASSEMBLER`),
so a normal build and all existing tests are byte-for-byte unchanged. When enabled, it
deletes the one clause that the shipping code has and stock lacks:

```c
#if defined(CONFIG_VULN_DEMO_REASSEMBLER) && CONFIG_VULN_DEMO_REASSEMBLER
    if (len <= 0) { rxCollecting = false; return DMR_DATA_RX_ERROR; }   // bound REMOVED
#else
    if ((len <= 0) || ((rxBytes + len) > DMR_DATA_MAX_PACKET)) {        // shipping guard
        rxCollecting = false; return DMR_DATA_RX_ERROR;
    }
#endif
    memcpy(&p->data[rxBytes], &burst->payload[skip], len);
    rxBytes += len;
```

Gating it (rather than shipping a silently-vulnerable reassembler) keeps this an honest
teaching artifact: it applies cleanly against the latest code, but it is a labeled switch
you must throw, not a backdoor.

## The PoC (`freertos-patch/dmrDataVulnDemoTest.c`)

A host unit test that drives the **real** `dmrDataRxBurst()` with a forged over-length
block train: a valid DMR data header declaring 60 blocks, then rate-1/2 blocks of 24 bytes.
The buffer `dmrDataRxPacket.data[]` is 612 bytes, so the 26th block (25×24 = 600, 26×24 =
624) is the one that overflows.

Build both ways against the real firmware sources (from `tests/host/` in a RadioFoundry
checkout):

```bash
CORE=../../core; ROOT=../..
CF="-std=gnu99 -Wall -Wextra -Wno-unused-parameter -g -I$CORE -I$ROOT/drivers -D__attribute__(x)="
SAN="-fsanitize=address,undefined -fno-omit-frame-pointer"
SRC="dmrDataVulnDemoTest.c $CORE/dmr/dmrData.c $CORE/hotspot/dmrDataFrame.c $CORE/dmr/fec/dmrFec.c"
clang $CF $SAN                                   -o vd_safe $SRC
clang $CF $SAN -DCONFIG_VULN_DEMO_REASSEMBLER=1  -o vd_vuln $SRC
```

## Result (captured in `proofs/`)

**SAFE** (`freertos-host-safe.log`) — the guard rejects the overflowing block:
```
PASS: SAFE build rejected the overflowing block 26 with RX_ERROR; no OOB write.
```

**VULN** (`freertos-host-vuln-asan.log`) — ASan catches the write off the end of the buffer:
```
ERROR: AddressSanitizer: global-buffer-overflow ... WRITE of size 24
    #1 dmrDataRxBurst dmrData.c:1725
    #2 main dmrDataVulnDemoTest.c:114
... 0 bytes after global variable 'privacy' ... 40 bytes before 'txPacket'
```

The write lands in the globals laid out right after `data[612]` — the write-what-where
primitive made visible. On a real device (no ASan redzones) it would keep writing into
whatever the linker placed there; what that buys an attacker depends on the RTOS, which is
the subject of [03-ucos3-weaponization.md](03-ucos3-weaponization.md).

## On-target: the full chain on FreeRTOS in QEMU

The host ASan test above proves the **write primitive** deterministically but stops at the
redzone. [`../freertos-qemu/`](../freertos-qemu/) carries it all the way through on a real
CK803S FreeRTOS image under `qemu-system-cskyv2 -M dm32`, using the **same real reassembler**:
the linear overflow lands `&shellcode` on a deferred-callback fn-ptr (`g_defcb`, the FreeRTOS
twin of the µC/OS-III target) that a genuine FreeRTOS task then calls — PC and argument both
attacker-controlled. The SAFE (guarded) build rejects the identical train. See
[`../freertos-qemu/BUILD.md`](../freertos-qemu/BUILD.md) and the captured
`../freertos-qemu/proofs/` logs. This makes the FreeRTOS half parallel to the µC/OS-III half:
both now have a complete arbitrary-write → control-flow-hijack run, not just the host primitive.
