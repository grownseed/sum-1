/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 bare-metal M-VAVE SMK-37 (JieLi AC7911B / wl82) linker script.
 * Code & rodata execute in place from XIP flash (app.bin offset 0 = 0x02000120).
 * SMK-37 app slot is 0x97400 (619,520 B) inside PRCT [0x004000..0x09D000).
 * .ram_text (flash driver) is copied to RAMTEXT (0x01C00000); .data to RAM.
 * RAM spans 0x01C08000..0x01C74000 (432 KiB).
 * 0x01C7FD50.. is reserved by boot ROM / SPL (boot info, mailbox, vector table). */
MEMORY
{
    XIP     (rx)  : ORIGIN = 0x02000120, LENGTH = 0x97400
    RAMTEXT (rwx) : ORIGIN = 0x01C00000, LENGTH = 0x6000
    RAM     (rwx) : ORIGIN = 0x01C08000, LENGTH = 432K
    NOINIT  (rw)  : ORIGIN = 0x01C7C000, LENGTH = 0x3D50
}

SECTIONS
{
    .text : {
        KEEP(*(.text.crt0))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
        _etext = .;
    } > XIP

    .ram_text : {
        _rt_start = .;
        KEEP(*(.ram_text*))
        . = ALIGN(4);
        _c1_start = .;
        KEEP(*(.c1_text*))
        . = ALIGN(4);
        _c1_end = .;
        _rt_end = .;
    } > RAMTEXT AT > XIP
    _rt_load = LOADADDR(.ram_text);

    /* Wi-Fi frame DMA buffers MUST sit below FM1_WIFI_DMA_TOP (0x01C20000).
     * Placing .wifi_dma first in RAM pins them at 0x01C08000..0x01C09000. */
    .wifi_dma (NOLOAD) : {
        . = ALIGN(4);
        _wifi_dma_start = .;
        KEEP(*(.wifi_dma*))
        . = ALIGN(4);
        _wifi_dma_end = .;
    } > RAM

    .data : {
        . = ALIGN(4);
        _data_start = .;
        *(.data*)
        *(.sdata*)
        . = ALIGN(4);
        _data_end = .;
    } > RAM AT > XIP
    _data_load = LOADADDR(.data);

    .bss (NOLOAD) : {
        _bss_start = .;
        *(.bss*)
        *(.sbss*)
        *(COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > RAM

    .noinit (NOLOAD) : {
        *(.noinit*)
    } > NOINIT

    _guard0     = 0x01C74000;
    _ustack_lo  = 0x01C74100;
    _ustack_top = 0x01C7A000;
    _guard1     = 0x01C7A000;
    _sstack_lo  = 0x01C7A100;
    _sstack_top = 0x01C7C000;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
    }
}
