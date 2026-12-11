/*
*  reasm -- bug#2 reproduction (see reasm.h). The offset counter is never bounded, so a fragment stream
*  marches past the 810-byte buffer, overwrites the counter at +0x384, and becomes an arbitrary write.
*/
#include "reasm.h"
#include "hmem.h"

extern void  BSP_UART_Puts  (const char *s);
extern void  BSP_UART_PutHex(CPU_INT32U v);

/* Exact-offset fidelity guards (the 810-byte self-hijack depends on these). */
_Static_assert(__builtin_offsetof(reasm_t, fragsize) == 0x3bu,  "fragsize must be @0x3b");
_Static_assert(__builtin_offsetof(reasm_t, buffer)   == 0x5au,  "buffer must be @0x5a (90)");
_Static_assert(__builtin_offsetof(reasm_t, counter)  == 0x384u, "counter must be @0x384");
_Static_assert(__builtin_offsetof(reasm_t, bitmap)   == 0x388u, "bitmap must be @0x388");
_Static_assert(__builtin_offsetof(reasm_t, max)      == 0x38au, "max must be @0x38a");

void  Reasm_Init (reasm_t *r)
{
    CPU_INT32U i;
    CPU_INT08U *p = (CPU_INT08U *)r;
    for (i = 0u; i < sizeof(*r); i++) {
        p[i] = 0u;
    }
}

void  Reasm_SetBurst (reasm_t *r, CPU_INT08U burst)
{
    /* stock @0x3024ff6/0x300c/0x3020: frame type -> max@+0x38a and stride; stride-2 is the fragment size */
    if (burst == 7u)       { r->max = 240u; r->fragsize = 12u - 2u; }
    else if (burst == 8u)  { r->max = 511u; r->fragsize = 18u - 2u; }
    else if (burst == 10u) { r->max = 271u; r->fragsize = 24u - 2u; }
    else                   { r->max = 0u;   r->fragsize = 0u;       }
}

/*
*  ACCUMULATION path (stock 0x3025064..0x3025080): copy `size` bytes to buffer+counter, then counter +=
*  size. The counter is NEVER checked against the buffer or the max -> enough fragments overrun the
*  810-byte buffer, overwrite the counter at +0x384, and the write destination becomes attacker-chosen.
*/
void  Reasm_Frame (reasm_t *r, const CPU_INT08U *frag, CPU_INT08U size)
{
    hmemcpy(&r->buffer[r->counter], frag, (CPU_INT32U)size);  /* <-- OOB once counter grows            */
    r->counter += size;                                       /* uncapped                              */
}

/*
*  DIRECT-OFFSET path (stock 0x30250a6..0x30250ae): offset = (received seq byte >> 1) * fragsize, stored
*  straight to the counter, then copy at buffer+offset. The attacker picks the write offset from the
*  fragment's sequence byte -- no check that seq < max fragments.
*/
void  Reasm_FrameSeq (reasm_t *r, const CPU_INT08U *frag, CPU_INT08U size, CPU_INT08U seq)
{
    r->counter = (CPU_INT32U)(seq >> 1) * (CPU_INT32U)size;   /* attacker-chosen offset                */
    hmemcpy(&r->buffer[r->counter], frag, (CPU_INT32U)size);  /* <-- OOB for large seq                 */
}

/*
*  ARBITRARY WRITE (post-self-hijack consequence): set the counter so buffer+counter == abs, then copy.
*  C pointer arithmetic wraps at 32 bits, so buffer + (abs - buffer) == abs for ANY abs (above or below).
*  This is the weaponizable primitive bug#2 yields once the counter is attacker-controlled.
*/
void  Reasm_ArbWrite (reasm_t *r, CPU_INT32U abs, const CPU_INT08U *data, CPU_INT08U len)
{
    r->counter = abs - (CPU_INT32U)&r->buffer[0];            /* make buffer+counter resolve to `abs`  */
    hmemcpy(&r->buffer[r->counter], data, (CPU_INT32U)len);  /* write `data` at `abs`                 */
}

/* ---------------------------------------------------------------------------------------------------
*  Sequence-tracking state, modeling the stock's SEPARATE globals that the reassembler consults (they are
*  NOT in the 0x3bfd4 struct): the new-sequence compare bytes at 0x3c370+6 / 0x33a40+5 and the per-sequence
*  state cluster at 0x3bc04 / 0x3c37c. The exact bit arithmetic of the bitmap/completion (stock 0x30250ce..)
*  is modeled structurally, not bit-for-bit -- annotated where inferred.
*  ------------------------------------------------------------------------------------------------- */
static  CPU_INT08U  g_seq_last;         /* stock 0x33a40+5 (last sequence id)                          */
static  CPU_INT08U  g_seq_state;        /* stock 0x3bc04 cluster (per-sequence state; 1 = in progress) */

/* Completion: the stock marks each received fragment in the bitmap (+0x388) and delivers once the frame's
*  expected fragments are all in. Expected count ~= ceil(max/fragsize), capped at the 16-bit bitmap width.
*  (Structural model of stock 0x30250ce..; not bit-exact.) */
int  Reasm_Complete (const reasm_t *r)
{
    CPU_INT32U expected;
    CPU_INT16U mask;
    if (r->fragsize == 0u) { return 0; }
    expected = ((CPU_INT32U)r->max + (CPU_INT32U)r->fragsize - 1u) / (CPU_INT32U)r->fragsize;
    if (expected == 0u || expected > 16u) { expected = 16u; }
    mask = (CPU_INT16U)((expected >= 16u) ? 0xFFFFu : ((1u << expected) - 1u));
    return ((r->bitmap & mask) == mask) ? 1 : 0;
}

void  Reasm_Dispatch (reasm_t *r, CPU_INT08U burst, const CPU_INT08U *frag, CPU_INT08U size, CPU_INT08U seq)
{
    CPU_INT08U idx;

    /* (1) new-sequence detect (stock 0x3024fe0: cmpne *(0x3c370+6), *(0x33a40+5)). A change -> start a
     *     fresh reassembly: clear the counter + bitmap and mark the sequence active (stock sets the
     *     0x3bc04 state and 0x3bfd4+1). While a sequence is already active with the SAME seq, fragments
     *     accumulate -- this is what the 37-fragment self-hijack exercises. */
    if ((r->active == 0u) || (seq != g_seq_last)) {
        r->counter  = 0u;
        r->bitmap   = 0u;
        r->active   = 1u;                 /* +0x01 gate open                                            */
        r->path_sel = 1u;                 /* +0x0b: 1 = accumulation (stock default for LC/voice)       */
        g_seq_state = 1u;
    }
    g_seq_last = seq;

    /* (2) burst type -> max + stride/fragsize (stock 0x3024ff6 / 0x300c / 0x3020). */
    Reasm_SetBurst(r, burst);

    /* (3) per-sequence gate (stock: 0x3bc04 state -> 0x3c37c+2 == 1, and 0x3bfd4+1 == 1). */
    if ((g_seq_state != 1u) || (r->active != 1u)) {
        return;                           /* gate closed -> fragment dropped (no write)                 */
    }

    /* (4) path select (stock 0x3025056: *(0x3bfd4+0xb) == 1 -> accumulation, else direct-offset). Both
     *     paths are the uncapped OOB write; the harness uses accumulation for the self-hijack. */
    if (r->path_sel == 1u) {
        Reasm_Frame(r, frag, size);               /* ACCUMULATION  (stock 0x3025064)                   */
    } else {
        Reasm_FrameSeq(r, frag, size, seq);       /* DIRECT-OFFSET (stock 0x30250a6)                   */
    }

    /* (5) mark the fragment received in the bitmap (stock +0x388), then check completion. */
    idx = (CPU_INT08U)(seq >> 1);                  /* stock derives the index from the seq byte          */
    if (idx < 16u) { r->bitmap |= (CPU_INT16U)(1u << idx); }
    if (Reasm_Complete(r)) {
        /* all expected fragments in: the stock hands the assembled buffer up and resets. Modeled as a
         * reset (the harness observes the counter/bitmap, not a delivered payload). */
        r->active   = 0u;
        g_seq_state = 0u;
    }
}
