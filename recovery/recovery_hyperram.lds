OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(reset)

/*
 * U560 T4 (Cortex-A7) linker script, HyperRAM layout.
 *
 * Total DRAM allocation (HyperRAM chip): 0x50000000 - 0x51FFFFFF (32 MiB)
 * - 0x50000000 - 0x516FFFFF: cacheable recovery work memory (23 MiB)
 * - 0x51700000 - 0x51707FFF: bootloader reserved
 * - 0x51708000 - 0x51BFFFFF: cacheable application memory (5 MiB minus boot area)
 * - 0x51C00000 - 0x51FFFFFF: non-cacheable DMA window (4 MiB)
 */

MEMORY
{
    DDR_WORK (rw) : ORIGIN = 0x50000000, LENGTH = 0x01700000
    DDR (rwx) : ORIGIN = 0x51708000, LENGTH = 0x004F8000
    DDR_DMA (rw) : ORIGIN = 0x51C00000, LENGTH = 0x00400000
    RTT_NC (rw) : ORIGIN = 0x6020C000, LENGTH = 0x00001000
    TOPRAM_TRACE (rw) : ORIGIN = 0x6021C000, LENGTH = 0x00011000
    USB_NC (rw) : ORIGIN = 0x6022D000, LENGTH = 0x00001000
}

SECTIONS
{
    .text.reset :
    {
        . = ALIGN(4);
        KEEP(*(.text.reset))
        . = ALIGN(4);
    } > DDR

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.rodata)
        *(.rodata*)
        *(.glue_7)
        *(.glue_7t)
        . = ALIGN(4);
        _etext = .;
    } > DDR

    .ARM.exidx :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > DDR

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > DDR

    _sidata = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        . = ALIGN(16);
        _sbss = .;
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(16);
        _ebss = .;
        __bss_end__ = _ebss;
    } > DDR

    . = ALIGN(8);
    _end = .;
    PROVIDE(end = .);

    .recovery_work (NOLOAD) :
    {
        . = ALIGN(64);
        __recovery_work_start__ = .;
        *(.recovery_work)
        *(.recovery_work*)
        . = ALIGN(64);
        __recovery_work_end__ = .;
    } > DDR_WORK
    __recovery_work_limit__ = ORIGIN(DDR_WORK) + LENGTH(DDR_WORK);

    .dma_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __dma_uncached_start__ = .;
        *(.dma_uncached)
        *(.dma_uncached*)
        . = ALIGN(64);
        __dma_uncached_end__ = .;
    } > DDR_DMA
    __dma_uncached_limit__ = ORIGIN(DDR_DMA) + LENGTH(DDR_DMA);

    .rtt_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __rtt_uncached_start__ = .;
        *(.rtt_uncached)
        *(.rtt_uncached*)
        . = ALIGN(64);
        __rtt_uncached_end__ = .;
    } > RTT_NC

    .trace_shared (NOLOAD) :
    {
        . = ALIGN(64);
        __trace_shared_start__ = .;
        *(.trace_shared)
        *(.trace_shared*)
        . = ALIGN(64);
        __trace_shared_end__ = .;
    } > TOPRAM_TRACE

    .usb_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __usb_uncached_start__ = .;
        *(.usb_uncached)
        *(.usb_uncached*)
        . = ALIGN(64);
        __usb_uncached_end__ = .;
    } > USB_NC

    PROVIDE(_stack_top = ORIGIN(DDR) + LENGTH(DDR));

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
    }
}
