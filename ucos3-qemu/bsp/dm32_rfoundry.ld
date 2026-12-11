/* CK803S / real DM-32 behind the Baofeng bootloader (RadioFoundry/Open25 app layout).
 * The bootloader (0x03000000..0x0300C000, never written) jumps to the FIRST byte of the app at
 * APP_BASE = 0x0300C000 -- no DH_FLAG header; _start must be first. RAM 0x10000..0x43A00 (codec window above).
 * This is the relinked variant of dm32.ld used to flash the port via tools/dm32_migrate.py flash. */
ENTRY(_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x0300C000, LENGTH = 0x000DC000   /* app flash: 0x0300C000..0x030E8000 (codec slot) */
    IRAM  (rwx) : ORIGIN = 0x00010000, LENGTH = 0x00033A00   /* RAM up to the codec window 0x43A00            */
}

SECTIONS
{
    /* NO header: the Baofeng bootloader jumps straight to _start at APP_BASE (0x0300C000). */
    .text 0x0300C000 : {
        KEEP(*(.text.boot))     /* _start MUST be the first byte at 0x0300C000 */
        *(.text*)
        *(.rodata*)
        *(.gnu.linkonce.t.*)
        . = ALIGN(4);
    } > FLASH

    .vectors : ALIGN(1024) {    /* CK803 VBR table (1024-aligned), in flash */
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

    /* ---- stock-pinned RAW MEMORY CONSTRUCTS (unchanged RAM addresses; 1:1 with the silicon) ---- */
    .stock_event    0x0003a270 (NOLOAD) : { KEEP(*(.stock_event))    } > IRAM
    .stock_cdstcb   0x0003a298 (NOLOAD) : { KEEP(*(.stock_cdstcb))   } > IRAM
    .stock_reasm    0x0003bfd4 (NOLOAD) : { KEEP(*(.stock_reasm))    } > IRAM
    .stock_radiocfg 0x0003e08c (NOLOAD) : { KEEP(*(.stock_radiocfg)) } > IRAM
    .stock_defcb    0x0003e174 (NOLOAD) : { KEEP(*(.stock_defcb))    } > IRAM
    .stock_aprs     0x0003ed78 (NOLOAD) : { KEEP(*(.stock_aprs))     } > IRAM

    /DISCARD/ : { *(.comment) *(.eh_frame) }
}
