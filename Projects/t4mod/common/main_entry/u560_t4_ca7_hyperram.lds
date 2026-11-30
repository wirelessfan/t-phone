/*
 * U560 T4 (Cortex-A7) linker script, HyperRAM layout.
 *
 * AP DRAM allocation (HyperRAM chip): 0x51700000 - 0x51FFFFFF (9 MiB)
 * - 0x51700000 - 0x51707FFF: bootloader reserved
 * - 0x51708000 - 0x51C52FFF: cacheable application memory (5420 KiB)
 * - 0x51C53000 - 0x51DFFFFF: cached MAIN payload (1716 KiB, 1 MiB MMU sections)
 * - 0x51E00000 - 0x51E3FFFF: fixed uncached allocations (256 KiB)
 * - 0x51E40000 - 0x51E40FFF: retained AP crash report (4 KiB)
 * - 0x51E41000 - 0x51F7FFFF: uncached runtime reserve (1276 KiB)
 * - 0x51F80000 - 0x51FFFFFF: APDiag/CP shared memory (512 KiB)
 */

OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(reset)

MEMORY
{
    DDR (rwx) : ORIGIN = 0x51708000, LENGTH = 0x0054B000
    DDR_PAYLOAD (rw) : ORIGIN = 0x51C53000, LENGTH = 0x001AD000
    DDR_DMA_FIXED (rw) : ORIGIN = 0x51E00000, LENGTH = 0x00040000
    DDR_DMA_AP_CRASH (rw) : ORIGIN = 0x51E40000, LENGTH = 0x00001000
    DDR_DMA_RUNTIME (rw) : ORIGIN = 0x51E41000, LENGTH = 0x0013F000
    DDR_DMA_APDIAG_CP (rw) : ORIGIN = 0x51F80000, LENGTH = 0x00080000
    TOPRAM_VIRTIO (rw) : ORIGIN = 0x60207000, LENGTH = 0x00006900
    RTT_NC (rw) : ORIGIN = 0x6020E000, LENGTH = 0x00000C00 /* SDIO ADMA only */
    TOPRAM_USB_RNDIS_AGGR (rw) : ORIGIN = 0x6020EC00, LENGTH = 0x0000B800 /* ends at CP idle stack */
    TOPRAM_TRACE (rw) : ORIGIN = 0x6021C000, LENGTH = 0x00011000
}

SECTIONS
{
    /* Absolute allocator storage, accounted and reserved separately from heap. */
    .netbuf_main_storage (NOLOAD) :
    {
        __netbuf_main_start__ = .;
        . += LENGTH(DDR_PAYLOAD);
        __netbuf_main_end__ = .;
    } > DDR_PAYLOAD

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
        KEEP(*(.init))
        KEEP(*(.fini))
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

    .usb_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __usb_uncached_start__ = .;
        *(.usb_uncached)
        *(.usb_uncached*)
        . = ALIGN(64);
        __usb_uncached_end__ = .;
    } > DDR_DMA_FIXED
    __usb_uncached_limit__ = ORIGIN(DDR_DMA_FIXED) + 0x00001000;

    .dma_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __dma_uncached_start__ = .;
        *(.dma_uncached)
        *(.dma_uncached*)
        . = ALIGN(64);
        __dma_uncached_end__ = .;
    } > DDR_DMA_FIXED
    __dma_uncached_limit__ = ORIGIN(DDR_DMA_FIXED) + 0x0003BC00;
    __dma_runtime_limit__ = ORIGIN(DDR_DMA_RUNTIME) + LENGTH(DDR_DMA_RUNTIME);
    ASSERT(ORIGIN(DDR) + LENGTH(DDR) == ORIGIN(DDR_PAYLOAD), "app/MAIN boundary mismatch")
    ASSERT(__netbuf_main_end__ == ORIGIN(DDR_DMA_FIXED), "MAIN must end at NC boundary")
    ASSERT(ORIGIN(DDR_DMA_FIXED) + LENGTH(DDR_DMA_FIXED) == ORIGIN(DDR_DMA_AP_CRASH), "fixed/AP crash boundary mismatch")
    ASSERT(ORIGIN(DDR_DMA_AP_CRASH) + LENGTH(DDR_DMA_AP_CRASH) == ORIGIN(DDR_DMA_RUNTIME), "AP crash/runtime boundary mismatch")
    ASSERT(ORIGIN(DDR_DMA_RUNTIME) + LENGTH(DDR_DMA_RUNTIME) == ORIGIN(DDR_DMA_APDIAG_CP), "runtime/APDiag boundary mismatch")
    ASSERT(ORIGIN(DDR_DMA_APDIAG_CP) + LENGTH(DDR_DMA_APDIAG_CP) == 0x52000000, "AP allocation end mismatch")
    ASSERT(__dma_uncached_end__ <= __dma_uncached_limit__, "static DMA overlaps retained context/wake stack")

    .ap_crash_retained (NOLOAD) :
    {
        *(.ap_crash_retained)
    } > DDR_DMA_AP_CRASH

    /* Keep crash USB TX storage above the first 7 MiB raw replay capture. */
    .crashdump_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __crashdump_uncached_start__ = .;
        *(.crashdump_uncached)
        *(.crashdump_uncached*)
        . = ALIGN(64);
        __crashdump_uncached_end__ = .;
    } > DDR_DMA_RUNTIME

    /* Low-rate diagnostic relay storage leaves the cached network pools intact. */
    .usb_diag_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __usb_diag_uncached_start__ = .;
        *(.usb_diag_uncached)
        . = ALIGN(64);
        __usb_diag_uncached_end__ = .;
    } > DDR_DMA_RUNTIME
    __dma_runtime_start__ = __usb_diag_uncached_end__;
    ASSERT(__dma_runtime_start__ <= __dma_runtime_limit__, "NC runtime storage overflow")
    /* Reserve 14 KiB banked stacks plus room for the boot SYS stack. */
    ASSERT(_ebss <= _stack_top - 0x10000, "BSS leaves less than 64 KiB for boot stacks")

    .apdiag_cp_shared (NOLOAD) :
    {
        . = ALIGN(64);
        __apdiag_cp_shared_start__ = .;
        KEEP(*(.apdiag_cp_shared))
        KEEP(*(.apdiag_cp_shared*))
        . = ALIGN(64);
        __apdiag_cp_shared_end__ = .;
    } > DDR_DMA_APDIAG_CP
    __apdiag_cp_shared_limit__ = ORIGIN(DDR_DMA_APDIAG_CP) + LENGTH(DDR_DMA_APDIAG_CP);

    /* Account for runtime-allocated rings and fixed-address ADMA tables so
     * they participate in linker/map ownership checks. */
    .virtio_vring (NOLOAD) :
    {
        __virtio_vring_start__ = .;
        . += LENGTH(TOPRAM_VIRTIO);
        __virtio_vring_end__ = .;
    } > TOPRAM_VIRTIO

    .rtt_uncached (NOLOAD) :
    {
        . = ALIGN(64);
        __rtt_uncached_start__ = .;
        *(.rtt_uncached)
        *(.rtt_uncached*)
        . = ALIGN(64);
        __rtt_uncached_end__ = .;
    } > RTT_NC
    __rtt_uncached_limit__ = ORIGIN(RTT_NC) + LENGTH(RTT_NC);
    ASSERT(SIZEOF(.rtt_uncached) == 0, "RTT/BG log storage conflicts with exclusive SDIO ADMA reservation")
    .sdio_adma (NOLOAD) :
    {
        __sdio_adma_start__ = .;
        __sdio0_adma_start__ = .;
        . += 0x600;
        __sdio1_adma_start__ = .;
        . += 0x600;
        __sdio_adma_end__ = .;
    } > RTT_NC
    ASSERT(__virtio_vring_end__ <= __sdio_adma_start__, "virtio rings overlap SDIO ADMA")
    ASSERT(__sdio_adma_end__ <= ORIGIN(TOPRAM_USB_RNDIS_AGGR), "SDIO ADMA overlaps USB staging")

    .usb_rndis_aggr (NOLOAD) :
    {
        . = ALIGN(64);
        __usb_rndis_aggr_start__ = .;
        KEEP(*(.usb_rndis_aggr))
        KEEP(*(.usb_rndis_aggr*))
        . = ALIGN(64);
        __usb_rndis_aggr_end__ = .;
    } > TOPRAM_USB_RNDIS_AGGR
    __usb_rndis_aggr_limit__ = ORIGIN(TOPRAM_USB_RNDIS_AGGR) + LENGTH(TOPRAM_USB_RNDIS_AGGR);

    /* SDIO ADMA ends at 0x6020ec00, immediately followed by RX staging.
     * The three 14 KiB RX slots leave room for SG slabs.
     * SG=0 has no input section here. Each request has a contiguous 64-aligned slab. */
    .usb_sg_desc (NOLOAD) :
    {
        . = ALIGN(64);
        __usb_sg_desc_start__ = .;
        KEEP(*(.usb_sg_desc))
        KEEP(*(.usb_sg_desc.*))
        . = ALIGN(64);
        __usb_sg_desc_end__ = .;
    } > TOPRAM_USB_RNDIS_AGGR
    __usb_topram_free_start__ = __usb_sg_desc_end__;
    __cp_idle_stack_base__ = 0x6021A400;
    __usb_topram_free_end__ = __cp_idle_stack_base__;
    ASSERT(__usb_rndis_aggr_limit__ <= __cp_idle_stack_base__, "AP USB reservation overlaps CP idle stack")
    ASSERT(__usb_sg_desc_end__ <= __cp_idle_stack_base__, "AP DMA buffers overlap CP idle stack")
    ASSERT(__usb_sg_desc_start__ >= __usb_rndis_aggr_end__, "USB descriptors overlap RX staging")
    ASSERT(__usb_sg_desc_end__ <= __usb_rndis_aggr_limit__, "USB SG descriptors exceed freed TX staging")
    ASSERT(__usb_sg_desc_end__ <= ORIGIN(TOPRAM_TRACE), "USB descriptors overlap trace")

    .trace_shared (NOLOAD) :
    {
        . = ALIGN(64);
        __trace_shared_start__ = .;
        KEEP(*(.ps_phy_ocm_hdr))
        KEEP(*(.ps_phy_ocm_s))
        KEEP(*(.ps_phy_ocm_s1))
        KEEP(*(.ps_phy_ocm_s2))
        KEEP(*(.ps_phy_ocm_s3))
        KEEP(*(.phy2ps_trace))
        . = ALIGN(64);
        __trace_shared_end__ = .;
    } > TOPRAM_TRACE
    __trace_shared_limit__ = ORIGIN(TOPRAM_TRACE) + LENGTH(TOPRAM_TRACE);

    PROVIDE(_stack_top = ORIGIN(DDR) + LENGTH(DDR));

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
    }
}
