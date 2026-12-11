/*
*  pool_heap -- faithful model of the stock DM-32 segment bump allocator (see pool_heap.h).
*
*  Mirrors the reversed stock routines:
*     Pool_SegInit    <- stamp/init @0x0306acac  (magic, selfptr, base, cur, size, free)
*     Pool_Alloc      <- bump core  @0x0306ac5c  (align cur, bump, decrement free)
*     Pool_RemSizeGet <- rem-size   @0x0306af84  (magic check POOL|HEAP, return aligned free)
*     Pool_SegClr     <- seg clear  @0x0306b048  (magic -> NONE, bookkeeping zeroed)
*  No inline block headers, no free list, no per-block free -- exactly like the stock.
*/

#include "pool_heap.h"
#include <cpu.h>                 /* CPU_SR_ALLOC / CPU_CRITICAL_ENTER/EXIT -- the stock allocator
                                 * runs inside a critical section (lock @0x1018c / unlock @0x1019c). */

extern void  BSP_UART_Puts  (const char *s);
extern void  BSP_UART_PutHex(ph_u32 v);

/* Fidelity guard: the descriptor field offsets MUST match the reversed stock PCB. */
_Static_assert(__builtin_offsetof(pool_seg_t, magic)   == 0x00u, "magic must be @0x00");
_Static_assert(__builtin_offsetof(pool_seg_t, selfptr) == 0x04u, "selfptr must be @0x04");
_Static_assert(__builtin_offsetof(pool_seg_t, next)    == 0x08u, "next must be @0x08");
_Static_assert(__builtin_offsetof(pool_seg_t, prev)    == 0x0Cu, "prev must be @0x0C");
_Static_assert(__builtin_offsetof(pool_seg_t, addr)    == 0x18u, "addr must be @0x18");
_Static_assert(__builtin_offsetof(pool_seg_t, end)     == 0x1Cu, "end must be @0x1C");
_Static_assert(__builtin_offsetof(pool_seg_t, size_info)== 0x28u,"size_info must be @0x28");
_Static_assert(__builtin_offsetof(pool_seg_t, name)    == 0x34u, "name must be @0x34");
_Static_assert(__builtin_offsetof(pool_seg_t, base)    == 0x38u, "base must be @0x38");
_Static_assert(__builtin_offsetof(pool_seg_t, cur)     == 0x3Cu, "cur must be @0x3C");
_Static_assert(__builtin_offsetof(pool_seg_t, size)    == 0x40u, "size must be @0x40");
_Static_assert(__builtin_offsetof(pool_seg_t, free)    == 0x44u, "free must be @0x44");

/* Global doubly-linked list of segment descriptors (stock keeps one; links at desc +0x08/+0x0c). */
static pool_seg_t *g_seg_list_head;

pool_seg_t *Pool_SegListHead (void)
{
    return g_seg_list_head;
}

static void  pool_bookkeeping_clr (pool_seg_t *s)
{
    ph_u32 i;
    for (i = 0u; i < sizeof(s->rsvd10); i++) { s->rsvd10[i] = 0u; }
    s->addr      = (ph_u8 *)0;                  /* +0x18  (default HEAP leaves these 0)         */
    s->end       = (ph_u8 *)0;                  /* +0x1c                                        */
    s->rsvd20    = 0u;
    s->rsvd24    = 0u;
    s->size_info = 0u;                          /* +0x28                                        */
    s->rsvd2c    = 0u;
    s->rsvd30    = 0u;
    s->name      = (void *)0;                   /* +0x34                                        */
}

void  Pool_SegInit (pool_seg_t *s, void *base, ph_u32 size, ph_u32 magic)
{
    CPU_SR_ALLOC();
    s->magic   = magic;                        /* HEAP or POOL                                */
    s->selfptr = (void *)s;
    pool_bookkeeping_clr(s);
    s->base = (ph_u8 *)base;
    s->cur  = (ph_u8 *)base;                    /* bump pointer starts at base                 */
    s->size = size;
    s->free = size;

    CPU_CRITICAL_ENTER();                       /* prepend to the descriptor list              */
    s->prev = (pool_seg_t *)0;
    s->next = g_seg_list_head;
    if (g_seg_list_head != (pool_seg_t *)0) {
        g_seg_list_head->prev = s;
    }
    g_seg_list_head = s;
    CPU_CRITICAL_EXIT();
}

/*
*  Bump allocation -- instruction-faithful to the stock core @0x0306ac5c (verified against the
*  need-calc helper @0x0306abb8 for the count==1 case). Round `cur` up to `align`, form
*  need = pad + size, then: free>=need, and three UNSIGNED overflow guards (need>=pad, need>=size,
*  cur+need>=cur) exactly as the stock, in that order. Commit cur/free and return the aligned ptr.
*  No header is written, so consecutive allocations are physically contiguous.
*
*  NOTE: the stock divides by `align` with `divu` and has NO align==0 guard (align==0 faults on the
*  divide); its callers always pass a non-zero (power-of-2) alignment. We guard align==0 -> 1 so the
*  testbed cannot divide-by-zero; behaviour is identical for every alignment the stock actually uses.
*/
void  *Pool_Alloc (pool_seg_t *s, ph_u32 size, ph_u32 align)
{
    CPU_SR_ALLOC();
    ph_u32 cur;
    ph_u32 rem;
    ph_u32 pad;
    ph_u32 need;
    void  *ret = (void *)0;

    if (align == 0u) {
        align = 1u;
    }

    CPU_CRITICAL_ENTER();                         /* stock locks the bump (CPU_CRITICAL_ENTER)     */
    cur  = (ph_u32)s->cur;
    rem  = cur % align;                           /* 0x306ac5e..64 : divu/mult/subu -> cur % align */
    pad  = (rem != 0u) ? (align - rem) : 0u;      /* 0x306ac68..70                                 */
    need = pad + size;                            /* 0x306ac72                                      */

    /* Same tests, same short-circuit ORDER as the stock (all unsigned):
     *   free>=need (0x306ac7a), need>=pad (0x306ac7e), need>=size (0x306ac82), cur+need>=cur (0x306ac8a). */
    if ((s->free >= need) && (need >= pad) && (need >= size) && ((cur + need) >= cur)) {
        s->cur  = (ph_u8 *)(cur + need);          /* 0x306ac8e : seg->cur  = cur + need            */
        s->free = s->free - need;                 /* 0x306ac90..92 : seg->free -= need             */
        ret     = (void *)(cur + pad);            /* 0x306ac96 : return cur + pad                   */
    }
    CPU_CRITICAL_EXIT();
    return ret;
}

/*
*  Remaining size (stock @0x0306af84): valid only if the segment magic is POOL or HEAP (a cleared
*  NONE segment is rejected).  Returns the free bytes minus the alignment waste at `cur`.
*/
ph_u32  Pool_RemSizeGet (pool_seg_t *s, ph_u32 align, int *p_ok)
{
    CPU_SR_ALLOC();
    ph_u32 rem;
    ph_u32 pad;
    ph_u32 ret;

    if (align == 0u) {
        align = 1u;
    }
    CPU_CRITICAL_ENTER();                        /* stock @0x306af84 locks around the magic+read  */
    if (s->magic != POOL_MAGIC && s->magic != HEAP_MAGIC) {
        CPU_CRITICAL_EXIT();
        if (p_ok != (int *)0) { *p_ok = 0; }    /* invalid magic (e.g. NONE) -> err 10120       */
        return 0u;
    }
    rem = ((ph_u32)s->cur) % align;
    pad = (rem != 0u) ? (align - rem) : 0u;
    ret = (s->free > pad) ? (s->free - pad) : 0u;
    CPU_CRITICAL_EXIT();
    if (p_ok != (int *)0) { *p_ok = 1; }
    return ret;
}

/*
*  Whole-segment clear (stock @0x0306b048): the only "free" the stock offers -- it stamps the
*  descriptor magic to NONE and zeroes the bookkeeping. There is NO per-block free.
*/
void  Pool_SegClr (pool_seg_t *s)
{
    CPU_SR_ALLOC();
    CPU_CRITICAL_ENTER();                        /* stock @0x306b048 locks while clearing the desc */
    /* Splice the descriptor out of the list (stock create/clear @0x306b3ce..0x306b3f8). This is the
     * one allocator-metadata unlink the stock has; it operates on next/prev (+0x08/+0x0c), so a
     * corrupted descriptor turns it into a write-what-where -- but descriptors live in control
     * storage, reached only by an overflow that lands on one (not a generic data-buffer overflow). */
    if (s->prev != (pool_seg_t *)0) { s->prev->next = s->next; }
    else                            { g_seg_list_head = s->next; }
    if (s->next != (pool_seg_t *)0) { s->next->prev = s->prev; }

    s->magic   = NONE_MAGIC;
    s->selfptr = (void *)0;
    s->next    = (pool_seg_t *)0;
    s->prev    = (pool_seg_t *)0;
    pool_bookkeeping_clr(s);
    s->base = (ph_u8 *)0;
    s->cur  = (ph_u8 *)0;
    s->size = 0u;
    s->free = 0u;
    CPU_CRITICAL_EXIT();
}

/*
*  Pool_SegCreate (stock Mem_SegCreate @0x306b094): carve the child's region out of the parent's bump
*  pointer, then init the child as a POOL-tagged bump segment over it.  Children are carved sequentially
*  from the parent, reproducing the stock's hierarchical heap topology.
*/
int  Pool_SegCreate (pool_seg_t *parent, pool_seg_t *child, ph_u32 size, ph_u32 align)
{
    void *region;

    if (align == 0u) {
        align = 4u;                             /* stock carves the sub-region with align 4       */
    }
    region = Pool_Alloc(parent, size, align);   /* carve from parent (bump) -- locks internally   */
    if (region == (void *)0) {
        return 0;                               /* parent out of room                             */
    }
    Pool_SegInit(child, region, size, POOL_MAGIC);  /* child is a POOL bump segment; links itself  */
    /* created segments also carry region-info fields the stock sets at 0x306b3fa.. (addr/end/size) */
    child->addr      = (ph_u8 *)region;         /* +0x18                                          */
    child->end       = (ph_u8 *)region + size - 1u;  /* +0x1c = addr + size - 1 (stock 0x306b40e) */
    child->size_info = size;                    /* +0x28                                          */
    return 1;
}

static void  pool_put_magic (ph_u32 m)
{
    if      (m == POOL_MAGIC) { BSP_UART_Puts("POOL"); }
    else if (m == HEAP_MAGIC) { BSP_UART_Puts("HEAP"); }
    else if (m == NONE_MAGIC) { BSP_UART_Puts("NONE"); }
    else                      { BSP_UART_Puts("????"); }
}

void  Pool_Dump (pool_seg_t *s, const char *tag)
{
    BSP_UART_Puts("  -- seg ");
    BSP_UART_Puts(tag);
    BSP_UART_Puts(": magic=");
    pool_put_magic(s->magic);
    BSP_UART_Puts(" base=");  BSP_UART_PutHex((ph_u32)s->base);
    BSP_UART_Puts(" cur=");   BSP_UART_PutHex((ph_u32)s->cur);
    BSP_UART_Puts(" free=");  BSP_UART_PutHex(s->free);
    BSP_UART_Puts("  (no inline block headers)\n");
}
