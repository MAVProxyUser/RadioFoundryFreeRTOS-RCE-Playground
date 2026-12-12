# Mechanical differences: FreeRTOS vs µC/OS-III

Same bug class (an unbounded DMR reassembly offset → out-of-bounds write), two
firmware families, two memory layouts. The layout difference is the whole reason
the two halves of this repo weaponize the bug differently. Every address below
is taken from a real build map (`freertos-qemu/app.map`) or the reversed stock
layout the µC/OS-III proxy pins to (`ucos3-qemu/bsp/dm32.ld`,
`ucos3-qemu/src/dmr/reasm.c` static-asserts) — nothing here is invented.

---

## 1. The reassembly object — where the offset counter lives

This single difference decides whether the overflow is a **linear** write or a
**self-hijacking arbitrary** write.

### µC/OS-III / stock `.032`: counter sits *right after* the buffer

`reasm_t g_cds_reasm` @ `0x0003bfd4` (stock RAM). The offset counter is the very
next field after the 810-byte reassembly buffer:

```
          reasm_t @ 0x0003bfd4                     offset
   0x0003bfd4  +-------------------------------+   +0x000
               |  header / state fields        |
   0x0003c00f  |  fragsize                     |   +0x03b
               |  ...                          |
   0x0003c02e  +===============================+   +0x05a   &buffer[0]
               |                               |
               |   buffer[0 .. 809]   (810 B)  |
               |                               |
   0x0003c358  +===============================+   +0x384   counter  <-- buffer[810]
               |  bitmap                       |   +0x388           lands HERE
               |  max                          |   +0x38a
               +-------------------------------+
                      ^
                      |  copy loop:  memcpy(&buffer[counter], frag, size); counter += size;
                      |  counter is NEVER bounded.  After 810 bytes of fragments the NEXT
                      |  copy writes over `counter` itself  ==  SELF-HIJACK.
                      v
   Once counter is attacker-controlled:   &buffer[counter]  ==  ANY address
        counter = abs - &buffer[0]   =>   write `frag` bytes at absolute `abs`
        ==> WRITE-WHAT-WHERE (CWE-123)   e.g. aim at g_defcb @0x3e174, a TCB
            StkPtr, or a saved return address.
```

`&buffer[0] = 0x0003c02e`, `counter = 0x0003c358`; `0x3c358 − 0x3c02e = 0x32a =
810`, so `buffer[810]` **is** `counter`. (Offsets are enforced by
`_Static_assert` in `reasm.c`: `buffer @0x5a`, `counter @0x384`.)

### FreeRTOS / open RadioFoundry: offset is a *separate* static

`dmrDataRxPacket` @ `0x00019920`. Its `data[612]` is the **last** struct member,
and the running offset `rxBytes` is a **separate file-scope `static uint16_t`**
in `.bss` — not inside the packet. The overflow therefore cannot reach it:

```
          .cpuram region (ascending)              from app.map
   0x00019458  +-------------------------------+   __cpuram_start
               |  txPacket[612]                |
   0x000196bc  +-------------------------------+
               |  ipPacket[612]                |
   0x00019920  +===============================+   dmrDataRxPacket
               |  header fields (36 B)         |
   0x00019944  +-------------------------------+   &dmrDataRxPacket.data[0]
               |                               |
               |   data[0 .. 611]   (612 B)    |
               |                               |
   0x00019ba8  +===============================+   data[612]  ==  &g_defcb   <-- OOB
               |  g_defcb.fn   (4 B)           |            starts HERE, D = 612
               |  g_defcb.arg  (4 B)           |
               |  g_defcb.fired(4 B) + pad     |
   0x00019bb8  +-------------------------------+   __cpuram_end
               :                               :
               :  copy loop: memcpy(&data[rxBytes], payload, len); rxBytes += len;
               :  rxBytes is UNBOUNDED  -- but it is NOT in this region:
               :
   .bss  ....  +-------------------------------+
               |  static uint16_t rxBytes;     |   <-- a separate object; the overflow
               +-------------------------------+       never crosses it -> NO self-hijack
```

`&data[0] = 0x00019944`, `&g_defcb = 0x00019ba8`; `0x19ba8 − 0x19944 = 0x264 =
612`, so the **first** out-of-bounds byte (`data[612]`) is already `g_defcb.fn`.
The write is purely **linear** (CWE-787): WHERE = Σ(block length), reaching only
whatever the linker placed next. We place the fn-ptr target there on purpose.

> **This is the honest difference.** The *write primitive* (unbounded offset →
> OOB copy) and the eventual *control-flow hijack* (a called function pointer set
> to an attacker value) are identical on both. Only the **addressing** differs:
> µC/OS-III reaches an arbitrary absolute address by self-hijacking its counter;
> the open code reaches an adjacent object linearly. The FreeRTOS harness prints
> the measured distance `D` so this is inspectable, not asserted.

---

## 2. What the write lands on — control-flow hijack target

Both end in "a function pointer the RTOS later calls", but the dispatch path and
the object differ.

```
   µC/OS-III (stock proxy)                    FreeRTOS (open firmware)
   -----------------------                    ------------------------
   arbitrary write  --------+                 linear write  ----+
                            |                                   |
                            v                                   v
   g_defcb @0x3e174  (deferred-callback)      g_defcb @0x19ba8  (deferred-callback)
     .fn  <= &shellcode  (or bad PC)            .fn  <= &shellcode  (or bad PC)
     .arg <= attacker                           .arg <= attacker
                            |                                   |
   dispatched by the OS deferred-callback      called by a genuine FreeRTOS task
   mechanism (and/or OS_TMR callback)          (the timer-daemon pattern)
                            |                                   |
                            +---------------+-------------------+
                                            v
                               g_defcb.fn(g_defcb.arg)  ->  attacker code
                               no-NX RAM: the payload need not be ROP

   µC/OS-III ALSO has, because it reaches arbitrary addresses:
     - OS_TCB.StkPtr pivot:  overwrite a task's saved stack pointer (StkPtr @ +0x00
       of the TCB) -> on the next context switch the kernel restores a stack the
       attacker owns -> full register control via the restore frame.
     - saved return address: overwrite r15 in a saved context -> EPC == injected.
   The FreeRTOS linear model demonstrates the same PC-control via the fn-ptr set
   to an arbitrary address (EPC=1 build) -- see section 4.
```

---

## 3. The CPU context frame — identical on both

This is why the *weaponization* ports cleanly even though the RTOS differs: the
C-SKY CK803S exception/switch frame is the same 17 words (68 bytes) in both
ports. (FreeRTOS: `port/portasm.S`; µC/OS-III: `os_cpu_a.S` — verified live 1:1.)

```
   saved context frame (low -> high address), 17 words = 0x44 bytes
   +--------+---------------------------------------------+
   | +0x00  | r0     (also arg0 / pvParameters)           |
   | +0x04  | r1                                          |
   |  ...   |  ...                                        |
   | +0x34  | r13                                         |
   | +0x38  | r15    (link register = saved return addr)  |  <- overwrite => return-to-attacker
   | +0x3c  | PSR    (epsr)                               |
   | +0x40  | PC     (epc)                                |  <- fault EPC reads back here
   +--------+---------------------------------------------+
```

Because the frame layout matches, the same primitives (StkPtr pivot writing a
forged frame, saved-r15 overwrite → controlled EPC) describe both RTOSes; only
*how you reach* the frame differs (arbitrary write vs. placing the target in the
linear path).

---

## 4. Proof mapping (what each artifact actually runs)

| mechanic | µC/OS-III (`ucos3-qemu/`) | FreeRTOS (`freertos-qemu/`) |
|---|---|---|
| OOB write | counter self-hijack `0xdeadbf05` → arbitrary write | linear write, `D=612` to adjacent `g_defcb` |
| fn-ptr hijack → code exec | `g_defcb.fn` → `Pwned2` → shellcode (`g_sc_mark`) | `g_defcb.fn` → `shellcode` → `g_pwned` (`VULN=1`) |
| PC fully controlled | APRS `bug#1` → `EPC=0x77767574` | `EPC=1` build → `EPC=0x77767574` (same oracle) |
| shipping fix rejects it | n/a (stock has no guard) | `VULN=0` → block rejected, no write |
| TX reach-through | shimmed TX-key (no RF) | shimmed TX-key (no RF) |
| fault oracle | captures r0-r15/EPC/EPSR | `bsp/bsp.c:hrc_fault` captures EPC/PSR/vec |

Both EPC proofs use the **same injected value `0x77767574`** so they read 1:1.

---

## 5. One-line summary

> The bug is the same unbounded reassembly offset in both firmwares. On the stock
> µC/OS-III radio the offset counter sits adjacent to its buffer, so the overflow
> **rewrites the counter and becomes an arbitrary write**; in the open FreeRTOS
> code the offset is a separate variable, so the overflow is a **linear write into
> the adjacent object**. Everything downstream — the hijacked function pointer,
> the no-NX shellcode, the attacker-controlled EPC — is mechanically identical,
> which is exactly why the single missing bounds check (`freertos-patch/`) is the
> whole fix.

See also [04-rtos-split.md](04-rtos-split.md) (why the RTOS split exists) and the
runnable proofs under [`../freertos-qemu/`](../freertos-qemu/) and
[`../ucos3-qemu/`](../ucos3-qemu/).
