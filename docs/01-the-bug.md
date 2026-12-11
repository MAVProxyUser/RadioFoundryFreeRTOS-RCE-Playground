# 01 — The bug: an unbounded reassembly offset

## Protocol context

DMR delivers a data message (SMS, location, IP/UDP, raw short-data) as a **header burst**
that declares *blocks-to-follow*, then that many fixed-size **data blocks**. The receiver
stitches the blocks back into one packet buffer. The header is attacker-supplied and only
CRC-protected (keyless), so a transmitter that is merely monitoring the channel can forge
the whole sequence — no pairing, no authentication, no user interaction. Reception runs in
the firmware's data task automatically.

## The mistake

The reassembler keeps a running offset and copies each arriving block to `buffer + offset`,
then advances the offset by the block length — **without ever checking the offset against
the buffer size**:

```c
dst = buffer + counter;          // counter = running total of bytes so far
memcpy(dst, block, len);         // (1) copies off the end once counter > buffer size
counter += len;                  // (2) keeps growing, unbounded
```

Send more blocks than the buffer holds and the copy destination marches past the end of the
buffer into adjacent memory. The attacker chooses:

- **WHERE** the write lands — it is `buffer_base + Σ(block length)`, i.e. the number of
  blocks transmitted.
- **WHAT** is written — the block payload bytes.

That is a textbook out-of-bounds write (CWE-787) that composes into a write-what-where
(CWE-123).

## Stock (buggy) vs open RadioFoundry (fixed)

The reverse-engineered **stock DM-32 `.032`** reassembler (copy site `0x03024fd8`) has
exactly the shape above — no clamp.

The **open RadioFoundry / Open25** firmware (FreeRTOS) is the *corrected* version. Its
unconfirmed-data path keeps the identical running-offset copy but guards it:

```c
int len = burst->length - skip;
if ((len <= 0) || ((rxBytes + len) > DMR_DATA_MAX_PACKET)) {   // <-- the fix
    rxCollecting = false;
    return DMR_DATA_RX_ERROR;
}
memcpy(&p->data[rxBytes], &burst->payload[skip], len);
rxBytes += len;
```

`DMR_DATA_MAX_PACKET` is 612 and `p->data` is exactly that size. The single
`(rxBytes + len) > DMR_DATA_MAX_PACKET` clause is the entire difference between the
vulnerable stock radio and the safe open firmware. (Its confirmed-data path goes further
and writes by a *validated block index* rather than a running offset — safer still.)

This is why a from-scratch audit of the open code finds nothing: it is already fixed. The
lesson therefore **ports the stock mistake back** into the open code (gated, off by
default) to make the write primitive reproducible against the latest open source — see
[02-freertos-write-primitive.md](02-freertos-write-primitive.md) — and demonstrates the
weaponized consequence on a µC/OS-III proxy of the actual radio — see
[03-ucos3-weaponization.md](03-ucos3-weaponization.md).

## The one-line fix

Clamp before the copy and the increment:
`if (counter + len > BUF_SIZE) { abort_reassembly(); return; }`, reset `counter` on
session start and error. That is what the open firmware already does and what a stock fix
needs.
