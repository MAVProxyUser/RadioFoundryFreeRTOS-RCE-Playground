/*
*********************************************************************************************************
*   pool_heap -- faithful model of the stock Baofeng DM-32 dynamic allocator.
*
*   REVERSED FROM THE STOCK IMAGE (firmware_analysis/GD25Q80_xip_0x03000000.dis):
*     stamp/init   @0x0306acac   validate/rem-size @0x0306af84   bump-alloc core @0x0306ac5c
*     seg clear    @0x0306b048   (public alloc entries call the bump core at 0x0306ac5c)
*
*   The stock allocator is a SEGMENT-BASED BUMP (sbrk-style) allocator -- the Micrium uC/LIB
*   `Mem_Seg` design, with custom ASCII magics tagging the SEGMENT DESCRIPTORS:
*       POOL = 0x4c4f4f50 ('P','O','O','L')
*       HEAP = 0x50414548 ('H','E','A','P')
*       NONE = 0x454e4f4e ('N','O','N','E')   (a cleared / destroyed descriptor)
*
*   Segment descriptor (reversed offsets, PCB @0x45200 on the stock):
*       +0x00 magic     POOL / HEAP / NONE
*       +0x04 selfptr
*       +0x08..0x37     descriptor bookkeeping (doubly-linked descriptor-list links, name, ...)
*       +0x38 base      segment base address
*       +0x3c cur       bump pointer (next free byte)
*       +0x40 size      total segment size
*       +0x44 free      remaining bytes
*
*   Allocation = align `cur` up, bump `cur += need`, `free -= need`, return the aligned pointer.
*   There is NO inline per-block header, NO free list, NO coalescing, and NO per-block free -- the
*   only "free" is clearing the WHOLE segment (magic -> NONE, bookkeeping zeroed).
*
*   EXPLOITABILITY (honest): allocations carry no inline metadata and there is no free list, so there
*   is no glibc-style unlink / metadata write-what-where, and no per-block free (no UAF/double-free).
*   A linear overflow past a bump-allocated buffer corrupts the ADJACENT allocated object's DATA
*   (layout-dependent).  ONE allocator-metadata avenue DOES exist, though: on the stock the default
*   segment's PCB descriptor sits IMMEDIATELY AFTER its managed region (region [0x42a00,0x45200),
*   PCB @0x45200), so an overflow from the TOP-MOST allocation that runs past the region end reaches
*   the PCB and can corrupt `cur`(+0x3c)/`free`(+0x44)/`magic`. Overwriting `cur` redirects the NEXT
*   allocation to an attacker-chosen address (the returned pointer becomes attacker-controlled) -- a
*   conditional write primitive, NOT a generic one (it needs the overflowing buffer at/near the top of
*   the heap). The descriptor-LIST splice (create/clear) also unlinks, but that list lives inside the
*   PCB control area, reached only by the same top-of-heap overflow, not by an arbitrary buffer.
*   This model reproduces that real layout; it does NOT fabricate a free-list unlink the stock lacks.
*********************************************************************************************************
*/

#ifndef  POOL_HEAP_H
#define  POOL_HEAP_H

typedef unsigned int    ph_u32;
typedef unsigned char   ph_u8;

#define  POOL_MAGIC   0x4c4f4f50u     /* 'P','O','O','L' */
#define  HEAP_MAGIC   0x50414548u     /* 'H','E','A','P' */
#define  NONE_MAGIC   0x454e4f4eu     /* 'N','O','N','E' (cleared descriptor) */

typedef struct pool_seg {             /* segment descriptor; offsets match the stock PCB */
    ph_u32            magic;          /* +0x00  POOL / HEAP / NONE                              */
    void             *selfptr;        /* +0x04                                                 */
    struct pool_seg  *next;           /* +0x08  descriptor-list forward link (stock +0x08)      */
    struct pool_seg  *prev;           /* +0x0c  descriptor-list backward link (stock +0x0c)     */
    ph_u8             rsvd10[0x08];   /* +0x10..0x17                                            */
    ph_u8            *addr;           /* +0x18  region base   (created segs; 0 on default HEAP) */
    ph_u8            *end;            /* +0x1c  region end = addr + size - 1  (stock 0x306b40e) */
    ph_u32            rsvd20;         /* +0x20                                                 */
    ph_u32            rsvd24;         /* +0x24                                                 */
    ph_u32            size_info;      /* +0x28  region size   (created segs; stock 0x306b414)   */
    ph_u32            rsvd2c;         /* +0x2c                                                 */
    ph_u32            rsvd30;         /* +0x30                                                 */
    void             *name;          /* +0x34  name pointer  (created segs; stock 0x306b418)   */
    ph_u8            *base;           /* +0x38                                                 */
    ph_u8            *cur;            /* +0x3c  bump pointer                                    */
    ph_u32            size;           /* +0x40                                                 */
    ph_u32            free;           /* +0x44                                                 */
} pool_seg_t;

void   Pool_SegInit    (pool_seg_t *s, void *base, ph_u32 size, ph_u32 magic);
void  *Pool_Alloc      (pool_seg_t *s, ph_u32 size, ph_u32 align);   /* bump; 0 if insufficient */
ph_u32 Pool_RemSizeGet (pool_seg_t *s, ph_u32 align, int *p_ok);     /* remaining, aligned */
void   Pool_SegClr     (pool_seg_t *s);                               /* whole-segment "free" -> NONE */
void   Pool_Dump       (pool_seg_t *s, const char *tag);

/*
*  Pool_SegCreate (stock Mem_SegCreate @0x306b094): carve a child segment's region OUT OF `parent`'s
*  bump pointer (via Pool_Alloc on the parent), initialize `child` as a POOL-tagged bump segment over
*  that carved region, and splice `child` into the global descriptor list.  Returns 1 on success, 0 if
*  the parent lacks room.  This reproduces the stock's HIERARCHICAL heap: children are carved
*  sequentially from the parent, so a child region is physically adjacent to the next-carved child and
*  to the parent's remaining space -- the layout a cross-segment overflow traverses.
*/
int        Pool_SegCreate  (pool_seg_t *parent, pool_seg_t *child, ph_u32 size, ph_u32 align);
pool_seg_t *Pool_SegListHead(void);                                  /* head of the descriptor list */

#endif
