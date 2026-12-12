/* SPDX-License-Identifier: MIT
 * CK803S / QEMU -M dm32, FreeRTOS build: flash image (header + XIP code) with
 * RAM data/stacks/reassembly-buffers in IRAM. Board boots PC = *(flash+0x04)
 * = 0x03001000 = _start.
 *
 * The .cpuram region holds the real reassembler's buffers (dmrDataRxPacket,
 * txPacket, ipPacket -- all RFOUNDRY_CPU_RAM). The attack TARGET (a FreeRTOS
 * static timer control block, section .cpuram.target) is placed IMMEDIATELY
 * after them, at a higher address, so the reassembler's linear out-of-bounds
 * write can reach its pxCallbackFunction. __cpuram_start/_end bound the region
 * the BSP zeroes at boot.
 */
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
        *(.ramfunc)             /* FreeRTOS port context-switch / interrupt entry */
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

    /* ---- reassembly buffers + the adjacent attack target ---- */
    .cpuram (NOLOAD) : {
        . = ALIGN(8);
        __cpuram_start = .;
        *(.cpuram)              /* dmrDataRxPacket, txPacket, ipPacket (ascending) */
        . = ALIGN(8);
        __cpuram_target = .;
        KEEP(*(.cpuram.target)) /* <-- the FreeRTOS static timer control block */
        . = ALIGN(8);
        __cpuram_end = .;
    } > IRAM

    . = ALIGN(8);
    . = . + 0x00004000;         /* 16 KB boot/main stack */
    _estack = .;

    . = ALIGN(8);
    __irq_stack_bottom = .;
    . = . + 0x00001000;         /* 4 KB interrupt stack (hrc_irq_entry switches to its top) */
    __irq_stack_top = .;

    /DISCARD/ : { *(.comment) *(.eh_frame) }
}
