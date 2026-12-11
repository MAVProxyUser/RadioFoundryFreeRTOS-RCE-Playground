/* CK803S / QEMU -M dm32: flash image (header + XIP code) with RAM data in IRAM.
 * Board boots: PC = *(flash+0x04) = 0x03001000 = _start. */
ENTRY(_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x03000000, LENGTH = 0x00100000   /* 1 MB program flash (XIP) */
    IRAM  (rwx) : ORIGIN = 0x00010000, LENGTH = 0x00048000   /* 288 KB RAM */
}

SECTIONS
{
    .header 0x03000000 : {
        LONG(0x0c646874)        /* DH_FLAG   (stock: "thd\x0c") */
        LONG(0x03001000)        /* reset entry word -> _start */
        LONG(0x0f647874)        /* header field (stock: "txd\x0f") */
    } > FLASH

    .text 0x03001000 : {
        KEEP(*(.text.boot))     /* _start first */
        *(.text*)
        *(.rodata*)
        *(.gnu.linkonce.t.*)
        . = ALIGN(4);
    } > FLASH

    .vectors : ALIGN(1024) {    /* CK803 VBR table (1024-aligned), kept in flash */
        KEEP(*(.vectors))
        . = ALIGN(4);
    } > FLASH

    _etext = .;                 /* .data LMA (in flash, right after .text/.vectors) */

    .data : AT(_etext) {
        . = ALIGN(4);
        _data_start = .;
        *(.data*)
        . = ALIGN(4);
        _data_end = .;
    } > IRAM

    .bss : {
        . = ALIGN(4);
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > IRAM

    . = ALIGN(8);
    . = . + 0x00004000;         /* 16 KB boot/main stack */
    _estack = .;

    /* ---- stock-pinned RAW MEMORY CONSTRUCTS ----
     * The exploit mucks with raw memory at the stock's real RAM addresses, so the structures it touches are
     * placed at those exact addresses (NOLOAD/bss-like; each is zeroed/inited at runtime by its Init). This
     * makes the overflow targets, the arb-write destinations and the RX wait object 1:1 with the silicon.
     * (All within IRAM 0x10000..0x58000; non-overlapping, ascending.) */
    .stock_event    0x0003a270 (NOLOAD) : { KEEP(*(.stock_event))    } > IRAM   /* OS_FLAG_GRP "event"      */
    .stock_cdstcb   0x0003a298 (NOLOAD) : { KEEP(*(.stock_cdstcb))   } > IRAM   /* OS_TCB cds (stock 0x3a298)*/
    .stock_reasm    0x0003bfd4 (NOLOAD) : { KEEP(*(.stock_reasm))    } > IRAM   /* reasm_t g_cds_reasm      */
    .stock_radiocfg 0x0003e08c (NOLOAD) : { KEEP(*(.stock_radiocfg)) } > IRAM   /* radio cfg (gate @+0x11)  */
    .stock_defcb    0x0003e174 (NOLOAD) : { KEEP(*(.stock_defcb))    } > IRAM   /* defcb_t g_defcb          */
    .stock_aprs     0x0003ed78 (NOLOAD) : { KEEP(*(.stock_aprs))     } > IRAM   /* APRS staging @0x3ed78    */

    /DISCARD/ : { *(.comment) *(.eh_frame) }
}
