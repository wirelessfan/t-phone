/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_addr.h
Description : U560 memory map and shared region addresses.
History:
***************************************************************************/

#ifndef U560_ADDR_H
#define U560_ADDR_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#endif

#ifndef __ASSEMBLER__
#ifdef __cplusplus
extern "C" {
#endif
#endif

#define U560_KIB                     1024u
#define U560_MIB                     (1024u * U560_KIB)

/* AP memory layout. Keep this header and the linker scripts in sync. */
#define U560_AP_P1_DRAM_BASE         0x20000000u
#define U560_AP_T4_DRAM_BASE         0x51700000u
#define U560_CP_P1_DRAM_BASE         0x26000000u
#define U560_CP_T4_DRAM_BASE         0x50000000u
#define U560_CP_DRAM_SIZE            (23u * U560_MIB)
#define U560_CP_DRAM_MB              23u
#define U560_AP_P1_DRAM_MMU_BASE     U560_AP_P1_DRAM_BASE
#define U560_AP_T4_DRAM_MMU_BASE     U560_AP_T4_DRAM_BASE
#ifndef U560_AP_DRAM_BASE
#define U560_AP_DRAM_BASE            U560_AP_P1_DRAM_BASE
#endif
#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE)
#define U560_CP_DRAM_BASE            U560_CP_T4_DRAM_BASE
#else
#define U560_CP_DRAM_BASE            U560_CP_P1_DRAM_BASE
#endif

/* CP reports len=0 until it offers a permanent MAIN lease.
 * A 2 MiB grant need not be section-aligned, so it can cover 3 sections.
 * Recovery and P1 never accept CP memory, even if the option is set. */
#define U560_CP_MAINBUF_EXT_MAX_SIZE (2u * U560_MIB)
#ifndef U560_CP_MAINBUF_EXT_ENABLE
#define U560_CP_MAINBUF_EXT_ENABLE 1
#endif
#if U560_CP_MAINBUF_EXT_ENABLE && (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#define U560_CP_MAINBUF_EXT_SUPPORTED 1
#else
#define U560_CP_MAINBUF_EXT_SUPPORTED 0
#endif

#ifdef U560_RECOVERY_FULL_HYPERRAM
/* Recovery owns all HyperRAM: 23 MiB work + 5 MiB app, then 4 MiB NC. */
#define U560_AP_DRAM_SIZE            (32u * U560_MIB)
#define U560_DRAM_MMU_CACHED_BASE    0x50000000u
#define U560_DRAM_MMU_CACHED_MB      28u
#define U560_DRAM_DMA_MB             4u
#elif (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE)
#define U560_AP_DRAM_SIZE            (9u * U560_MIB)
#define U560_DRAM_MMU_CACHED_BASE    U560_AP_T4_DRAM_MMU_BASE
/* Normal image: 7 MiB cached sections (app + MAIN payload), 2 MiB NC tail. */
#define U560_DRAM_MMU_CACHED_MB      7u
#define U560_DRAM_DMA_MB             2u
#else
#define U560_AP_DRAM_SIZE            (9u * U560_MIB)
#define U560_DRAM_MMU_CACHED_BASE    U560_AP_P1_DRAM_MMU_BASE
#define U560_DRAM_MMU_CACHED_MB      6u
#define U560_DRAM_DMA_MB             3u
#endif
#define U560_DRAM_MMU_CACHED_SIZE    (U560_DRAM_MMU_CACHED_MB * U560_MIB)
#define U560_DRAM_DMA_BASE           (U560_DRAM_MMU_CACHED_BASE + U560_DRAM_MMU_CACHED_SIZE)
#define U560_DRAM_DMA_SIZE           (U560_DRAM_DMA_MB * U560_MIB)
#define U560_DRAM_DMA_END            (U560_DRAM_DMA_BASE + U560_DRAM_DMA_SIZE)
#define U560_AP_BOOT_RESERVED_SIZE   0x00008000u
#define U560_AP_LOAD_ADDR            (U560_AP_DRAM_BASE + U560_AP_BOOT_RESERVED_SIZE)

#define U560_DRAM_CACHED_BASE        U560_DRAM_MMU_CACHED_BASE
/* Application reservation excludes MAIN in the normal T4 image. */
#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#define U560_DRAM_CACHED_SIZE        (U560_DRAM_MMU_CACHED_SIZE - U560_VIRTIO_NETBUF_MAIN_SIZE)
#else
#define U560_DRAM_CACHED_SIZE        U560_DRAM_MMU_CACHED_SIZE
#endif
#define U560_DRAM_CACHED_END         (U560_DRAM_CACHED_BASE + U560_DRAM_CACHED_SIZE)

/*
 * NC DRAM DMA window layout (normal T4 image: 2 MiB at 0x51E00000).
 * - fixed:   front 256 KiB for explicit statically assigned allocations such
 *            as USB uncached buffers, retained sleep context, wake stack, and
 *            static DMA scratch sections
 * - crash:   4 KiB retained AP crash report on normal T4 builds
 * - runtime: future-use tail space for scalable uncached runtime allocators
 * - apdiag: final 512 KiB reserved for APDiag <-> CP shared memory
 * The virtio/CP shared payload window (MAIN) lives in the cached section
 * span BEFORE this window; see the netbuf pool block below.
 */
#define U560_DRAM_DMA_FIXED_BASE     U560_DRAM_DMA_BASE
#define U560_DRAM_DMA_FIXED_SIZE     (256u * U560_KIB)
#define U560_DRAM_DMA_FIXED_END      (U560_DRAM_DMA_FIXED_BASE + U560_DRAM_DMA_FIXED_SIZE)

#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#define U560_AP_CRASH_RETAINED_SIZE  (4u * U560_KIB)
#define U560_DRAM_DMA_RUNTIME_BASE   (U560_DRAM_DMA_FIXED_END + U560_AP_CRASH_RETAINED_SIZE)
#else
#define U560_AP_CRASH_RETAINED_SIZE  0u
#define U560_DRAM_DMA_RUNTIME_BASE   U560_DRAM_DMA_SHARED_END
#endif
#define U560_APDIAG_CP_SHAREMEM_SIZE (512u * U560_KIB)
#define U560_APDIAG_CP_SHAREMEM_BASE (U560_DRAM_DMA_END - U560_APDIAG_CP_SHAREMEM_SIZE)
#define U560_APDIAG_CP_SHAREMEM_END  (U560_APDIAG_CP_SHAREMEM_BASE + U560_APDIAG_CP_SHAREMEM_SIZE)
#define U560_DRAM_DMA_RUNTIME_SIZE   (U560_APDIAG_CP_SHAREMEM_BASE - U560_DRAM_DMA_RUNTIME_BASE)
#define U560_DRAM_DMA_RUNTIME_END    (U560_DRAM_DMA_RUNTIME_BASE + U560_DRAM_DMA_RUNTIME_SIZE)

#define U560_DRAM_DMA_FUTURE_BASE    U560_DRAM_DMA_RUNTIME_BASE
#define U560_DRAM_DMA_FUTURE_SIZE    U560_DRAM_DMA_RUNTIME_SIZE
#define U560_DRAM_DMA_FUTURE_END     U560_DRAM_DMA_RUNTIME_END

/*
 * Retained CA7 deep-sleep context and warm-wakeup scratch stack live at the
 * top of the fixed uncached segment so CM3 can inspect them directly while
 * remaining clear of the shared virtio/CP window:
 *   retained ctx slot = [U560_CA7_RET_CTX_ADDR, U560_CA7_RET_CTX_ADDR + 0x200)
 *   retained guard    = [slot end, U560_CA7_WAKE_STACK_BOTTOM)
 *   wake stack        = [U560_CA7_WAKE_STACK_BOTTOM, U560_CA7_WAKE_STACK_TOP)
 */
#define U560_CA7_WAKE_STACK_SIZE     0x00004000u
#define U560_CA7_WAKE_STACK_TOP      U560_DRAM_DMA_FIXED_END
#define U560_CA7_WAKE_STACK_BOTTOM   (U560_CA7_WAKE_STACK_TOP - U560_CA7_WAKE_STACK_SIZE)
#define U560_CA7_RET_CTX_SIZE        0x00000200u
#define U560_CA7_RET_CTX_GUARD_SIZE  0x00000200u
#define U560_CA7_RET_CTX_OFFSET      (U560_DRAM_DMA_FIXED_SIZE - U560_CA7_WAKE_STACK_SIZE - U560_CA7_RET_CTX_GUARD_SIZE - U560_CA7_RET_CTX_SIZE)
#define U560_CA7_RET_CTX_ADDR        (U560_DRAM_DMA_FIXED_BASE + U560_CA7_RET_CTX_OFFSET)

/*
 * MAIN transit netbuf pool: cached payload reservation that ends flush at
 * the NC window boundary. The window base/size are handed to CP at runtime
 * via virtio_net_set_default_transport_config(), so CP needs no rebuild.
 * 1664B keeps a unified lower-layer headroom budget across transports.
 * The 128B front pad is the total lower-layer reservation seen from the
 * UNI-netbuf view; different PHY/link protocols consume that same headroom in
 * different ways. For example, virtio only uses part of it for its packet
 * header, while AIC WiFi may consume a larger share (such as its WiFi header).
 * In other words, the WiFi/virtio/RNDIS headers live inside this reserved
 * front headroom instead of being added on top of it.
 */
#define U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE  1664u
#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#define U560_VIRTIO_NETBUF_MAIN_COUNT      1056u
#else
#define U560_VIRTIO_NETBUF_MAIN_COUNT      768u
#endif
#define U560_VIRTIO_NETBUF_MAIN_BASE       U560_VIRTIO_SHM_BASE
#define U560_VIRTIO_NETBUF_MAIN_SIZE       (U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE * U560_VIRTIO_NETBUF_MAIN_COUNT)
#define U560_VIRTIO_NETBUF_MAIN_END        (U560_VIRTIO_NETBUF_MAIN_BASE + U560_VIRTIO_NETBUF_MAIN_SIZE)

#define U560_VIRTIO_SHM_LEGACY_SIZE  (1280u * U560_KIB)
#if !((U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM))
/* Legacy/recovery: shared payload window follows the fixed NC segment. */
#define U560_VIRTIO_SHM_BASE         U560_DRAM_DMA_FIXED_END
#define U560_VIRTIO_SHM_SIZE         U560_VIRTIO_SHM_LEGACY_SIZE
#else
/* MAIN is cache-mapped by the 7 MiB cached section span - pure 1 MiB
 * sections, no L2 small pages. There is no in-place cacheability switch;
 * the NC comparison baseline is the pre-cachelize master build. */
#define U560_VIRTIO_SHM_BASE         U560_DRAM_CACHED_END
#define U560_VIRTIO_SHM_SIZE         U560_VIRTIO_NETBUF_MAIN_SIZE
#endif
#define U560_VIRTIO_SHM_END          (U560_VIRTIO_SHM_BASE + U560_VIRTIO_SHM_SIZE)
#define U560_VIRTIO_SHM_MB           1u
/* Legacy window accounting names kept for tooling (mem_map_csv.py). */
#define U560_DRAM_DMA_SHARED_BASE    U560_VIRTIO_SHM_BASE
#define U560_DRAM_DMA_SHARED_SIZE    U560_VIRTIO_SHM_SIZE
#define U560_DRAM_DMA_SHARED_END     U560_VIRTIO_SHM_END
#if ((U560_VIRTIO_NETBUF_MAIN_BASE | U560_VIRTIO_NETBUF_MAIN_SIZE) & 63u)
#error "MAIN pool must stay 64-byte aligned (slot cache granule)"
#endif
#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#if (U560_VIRTIO_NETBUF_MAIN_END != (U560_DRAM_MMU_CACHED_BASE + U560_DRAM_MMU_CACHED_SIZE))
#error "MAIN payload must end flush at the NC window boundary"
#endif
#endif

/*
 * Small cached normal-path pool sizing.
 *
 * Phase 1 removes the historical uncached "FAST" pool from the shared DMA
 * window. The secondary pool now lives in normal cached DRAM and is meant for
 * CPU-heavy normal-path work such as lwIP/control packet assembly. We keep the
 * legacy FAST naming in some telemetry structures/tags for compatibility.
 */
#define U560_VIRTIO_NETBUF_NORMAL_SIZE       (16u * U560_KIB)
#define U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE  256u
#define U560_VIRTIO_NETBUF_NORMAL_COUNT      (U560_VIRTIO_NETBUF_NORMAL_SIZE / U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE)
/* Private downstream ACK rescue storage; ordinary allocations never use it. */
#define U560_VIRTIO_NETBUF_ACK_SLOT_SIZE     256u
#define U560_VIRTIO_NETBUF_ACK_COUNT         32u
#define U560_VIRTIO_NETBUF_ACK_SIZE          (U560_VIRTIO_NETBUF_ACK_SLOT_SIZE * U560_VIRTIO_NETBUF_ACK_COUNT)

#define U560_VIRTIO_NETBUF_FAST_SIZE       U560_VIRTIO_NETBUF_NORMAL_SIZE
#define U560_VIRTIO_NETBUF_FAST_SLOT_SIZE  U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE
#define U560_VIRTIO_NETBUF_FAST_COUNT      U560_VIRTIO_NETBUF_NORMAL_COUNT

/* Reserve TOPRAM shared SRAM for split vrings, matching the backend layout.
 * Current compact layout:
 *   RX vring: 512 entries -> ALIGN(vring_size(512, 64), 64) = 0x3480
 *   TX vring: 512 entries -> ALIGN(vring_size(512, 64), 64) = 0x3480
 * Reserve exactly 0x6900; SDIO ADMA begins at 0x6020e000.
 */
#define U560_TOPRAM_VIRTIO_VRING_BASE 0x60207000u
#define U560_TOPRAM_VIRTIO_VRING_SIZE 0x6900u
#define U560_TOPRAM_VIRTIO_VRING_END  (U560_TOPRAM_VIRTIO_VRING_BASE + U560_TOPRAM_VIRTIO_VRING_SIZE)
/* Match virtqueue_init(): desc/avail, 64-byte alignment, then used ring. */
#define U560_VIRTIO_RX_QUEUE_SIZE 512u
#define U560_VIRTIO_TX_QUEUE_SIZE 512u
#define U560_VRING_ALIGN64(n) (((n) + 63u) & ~63u)
#define U560_VRING_COMPACT_SIZE(n) \
    U560_VRING_ALIGN64(U560_VRING_ALIGN64(16u * (n) + 2u * (3u + (n))) + 8u + 8u * (n))
#define U560_TOPRAM_VIRTIO_VRING_ACTIVE_SIZE \
    (U560_VRING_COMPACT_SIZE(U560_VIRTIO_RX_QUEUE_SIZE) + U560_VRING_COMPACT_SIZE(U560_VIRTIO_TX_QUEUE_SIZE))
#define U560_TOPRAM_VIRTIO_VRING_ACTIVE_END  (U560_TOPRAM_VIRTIO_VRING_BASE + U560_TOPRAM_VIRTIO_VRING_ACTIVE_SIZE)

#define U560_RTT_NC_BASE             0x6020E000u
/* Legacy name: this window is exclusively SDIO ADMA, not RTT storage. */
#define U560_RTT_NC_SIZE             0xC00u
#define U560_RTT_NC_END              (U560_RTT_NC_BASE + U560_RTT_NC_SIZE)

/* SG: three RX slots, normally 14 KiB each, plus descriptor slabs in the
 * fixed 46 KiB linker region, ending before the CP idle stack. Non-SG is
 * no longer maintained: its legacy 3 RX + 2 TX uses 8 KiB per slot.
 * An RX arm reserves two consecutive half-slot granules; completion only
 * retains those touched by DMA. Keep the protocol's receive limit in sync. */
#define U560_CP_IDLE_STACK_BASE      0x6021A400u
#define U560_USB_RNDIS_AGGR_BASE      0x6020EC00u
#ifndef U560_USB_RNDIS_TX_SG_ENABLE
#define U560_USB_RNDIS_TX_SG_ENABLE 0
#endif
#ifndef U560_USB_RNDIS_RX_AGGR_14K_ENABLE
#define U560_USB_RNDIS_RX_AGGR_14K_ENABLE U560_USB_RNDIS_TX_SG_ENABLE
#endif
#if U560_USB_RNDIS_RX_AGGR_14K_ENABLE && !U560_USB_RNDIS_TX_SG_ENABLE
#error "14 KiB RX staging requires the SG backend"
#endif
#if U560_USB_RNDIS_RX_AGGR_14K_ENABLE
#define U560_USB_RNDIS_AGGR_BUF_SIZE  0x00003800u
#define U560_USB_RNDIS_AGGR_GRANULE_SIZE  0x00001C00u
#else
#define U560_USB_RNDIS_AGGR_BUF_SIZE  0x00002000u
#define U560_USB_RNDIS_AGGR_GRANULE_SIZE  0x00001000u
#endif
#if U560_USB_RNDIS_TX_SG_ENABLE
#define U560_USB_RNDIS_AGGR_BUF_COUNT 3u
#define U560_USB_RNDIS_AGGR_TX_BUF_COUNT 0u
#define U560_USB_RNDIS_AGGR_GRANULE_COUNT 6u
#else
#define U560_USB_RNDIS_AGGR_BUF_COUNT 5u
#define U560_USB_RNDIS_AGGR_TX_BUF_COUNT 2u
#define U560_USB_RNDIS_AGGR_GRANULE_COUNT 10u
#endif
#define U560_USB_RNDIS_AGGR_RX_BUF_COUNT 3u
/* Granules 0..5 are RX-only, 6..9 TX-only: under dual2 bursts the RX
 * pending trail can grow to the top of the pool, and a unified pool then
 * starves TX pair acquisition (tx pool drops = DL data loss). The fixed
 * partition restores the dedicated-TX-slot guarantee of the slot design
 * while keeping the granular RX cushion (arm pair + 4 pending singles). */
#define U560_USB_RNDIS_AGGR_RX_GRANULES   6u
#define U560_USB_RNDIS_AGGR_SIZE      (U560_USB_RNDIS_AGGR_BUF_SIZE * U560_USB_RNDIS_AGGR_BUF_COUNT)
#define U560_USB_RNDIS_AGGR_END       (U560_USB_RNDIS_AGGR_BASE + U560_USB_RNDIS_AGGR_SIZE)

#define U560_TRACE_SHARE_BASE        0x6021C000u
#define U560_TRACE_SHARE_END         0x6022D000u
#define U560_TRACE_SHARE_SIZE        (U560_TRACE_SHARE_END - U560_TRACE_SHARE_BASE)

/*
 * Keep USB uncached control / diag buffers in the fixed DRAM DMA segment so
 * the software-managed uncached front area stays together.
 */
#define U560_USB_NC_BASE             U560_DRAM_DMA_FIXED_BASE
#define U560_USB_NC_SIZE             0x1000u
#define U560_USB_NC_END              (U560_USB_NC_BASE + U560_USB_NC_SIZE)

/* Shared TOPRAM window (AP/CP SRAM), mapped as non-cacheable in bsp_mmu. */
#define U560_TOPRAM_SHARED_BASE      0x60200000u
#define U560_TOPRAM_SHARED_SIZE      (1u * U560_MIB)
#define U560_TOPRAM_SHARED_END       (U560_TOPRAM_SHARED_BASE + U560_TOPRAM_SHARED_SIZE)

#define U560_LLRAM_BASE              0x80800000u
#define U560_LLRAM_SIZE              (1u * U560_MIB)
#define U560_LLRAM_MB                1u

#define U560_PERIPH_BASE             0x60000000u
#define U560_PERIPH_SIZE             (256u * U560_MIB)
#define U560_PERIPH_MB               256u

/* Interrupt controller and console UART. */
#define U560_GIC_DIST_BASE           0x65001000u
#define U560_GIC_CPU_BASE            0x65002000u
#define U560_GIC_CPU_OFFSET          (U560_GIC_CPU_BASE - U560_GIC_DIST_BASE)

#define U560_UART_BASE               0x62007000u

/* ICC v2 interrupt lines at 0x6011C000. */
#define U560_M3A7_GIC_ID             32u
#define U560_CPCOMM_GIC_ID           33u
/*
 * ICC A7R8 trigger SET (A7 -> PS/CR8): CP/AP virtio doorbell and AT/AUX
 * vserial kicks. 0x6011C28C = U560_SOC_GLOBAL_ADDR + 0x28C in the CP ABI.
 */
#define U560_CPCOMM_AP2CP_SET_REG    0x6011C28Cu
/* ICC R8A7 trigger STA/CLEAR (PS -> A7): CPCOMM RX status line. */
#define U560_CPCOMM_CP2AP_STATUS_REG 0x6011C278u
#define U560_CPCOMM_CP2AP_CLEAR_REG  0x6011C27Cu
/*
 * Legacy CA7 <-> CM3 SYS-control doorbell used by deep-sleep/power-control
 * messages. Keep this explicit because it is separate from the CP/AP cpcomm
 * path above.
 *
 * ICC A7M3 trigger (A7 -> CM3): the SYS vserial TX kick must use this
 * register, not U560_CPCOMM_AP2CP_SET_REG (that one only reaches PS).
 * CM3 matches bit 0 (IPC_A7M3_VSERIAL_A_BIT) in its A7toM3_Handler.
 */
#define U560_ICC_A7M3_TRIGGER_SET_ADDR 0x6011C280u
/*
 * Separate A7M3 doorbell bits.  Bit 0 is the SYS vserial TX kick consumed by
 * the CM3 vserial handler; bit 1 is a bare wakeup request.  The AP only sets
 * bit 1 when CORE_STATUS_PS reads WHILE_WFI, and CM3 answers it with
 * u560_wakup_cr8(CR8_PS) without needing a vserial frame on the SYS channel.
 */
#define U560_ICC_A7M3_WAKE_PS_BIT      0x2u
/* ICC M3A7 trigger STA/CLEAR (CM3 -> A7): SYS RX on GIC32, bit 0. */
#define U560_ICC_M3A7_TRIGGER_STA_ADDR 0x6011C254u
#define U560_ICC_M3A7_TRIGGER_CLR_ADDR 0x6011C258u
#define U560_ICC_M3A7_VSERIAL_A_BIT    0x1u

#define U560_AON_RTC_CUR_CNT_ADDR    0x60101018u

/* U560 AMP virtio-net transport wiring. */
#define U560_VIRTIO_AMP_REGS_BASE      0x60205000u
#define U560_VIRTIO_AMP_AP2CP_INT_BASE U560_CPCOMM_AP2CP_SET_REG
#define U560_VIRTIO_AMP_CP2AP_INT_BASE 0x6011C274u
#define U560_VIRTIO_AMP_SET_OFFSET     0u
#define U560_AMP_CTRL_SHM_BASE         0x60206800u
#define U560_AMP_CTRL_SHM_SIZE         0x800u

#define U560_SDIO_ADMA2_DESC_BASE     0x6020E000u
/* 136 ADMA2-32 entries use 1088 B; hardware is configured for 32-bit DMA. */
#define U560_SDIO_ADMA2_DESC_SLOT_SIZE 0x600u
#define U560_SDIO_ADMA2_DESC_SIZE     (2u * U560_SDIO_ADMA2_DESC_SLOT_SIZE)
#define U560_SDIO_ADMA2_DESC_END      (U560_SDIO_ADMA2_DESC_BASE + U560_SDIO_ADMA2_DESC_SIZE)
#define U560_SDIO0_ADMA2_DESC_BASE    U560_SDIO_ADMA2_DESC_BASE
#define U560_SDIO1_ADMA2_DESC_BASE    (U560_SDIO_ADMA2_DESC_BASE + U560_SDIO_ADMA2_DESC_SLOT_SIZE)

/* Virtual serial channel layout:
 *   AT  ctrl: 0x60205100
 *   AUX ctrl: 0x60205120
 *   SYS ctrl: 0x60205140
 *
 * The SYS channel is consumed by the CM3 sleep/power-control backend and must
 * stay aligned with the CM3/mini project layout. AUX/NV uses the neighboring
 * control block at 0x60205120.
 */

/* 平台内存表独立保留地址，组件在编译期检查两份定义一致。 */
#define U560_MDM_CHAN_DESC_BASE 0x602052C0u
#define U560_MDM_CHAN_DESC_SIZE 64u

#define U560_VSERIAL_AUX_CTRL_BASE   0x60205120u
#define U560_VSERIAL_AUX_SHM_BASE    0x60205400u
#define U560_VSERIAL_AUX_SHM_SIZE    0x800u
#define U560_VSERIAL_AUX_BUF_SIZE    0x400u
#define U560_VSERIAL_AUX_RX_INT_MASK 0x80u
#define U560_VSERIAL_AUX_TX_INT_MASK 0x80u

#define U560_VSERIAL_SYS_CTRL_BASE   0x60205140u
#define U560_VSERIAL_SYS_SHM_BASE    0x60205c00u
#define U560_VSERIAL_SYS_SHM_SIZE    0x400u
#define U560_VSERIAL_SYS_BUF_SIZE    0x200u
#define U560_VSERIAL_SYS_RX_INT_MASK 0x001u
/* CM3 and A7 both use bit 0 on their respective M3A7 doorbells. */
#define U560_VSERIAL_SYS_TX_INT_MASK 0x001u

#define U560_VSERIAL_AT_CTRL_BASE    0x60205100u
#define U560_VSERIAL_AT_SHM_BASE     0x60206000u
#define U560_VSERIAL_AT_SHM_SIZE     0x800u
#define U560_VSERIAL_AT_BUF_SIZE     0x400u
#define U560_VSERIAL_AT_RX_INT_MASK  0x100u
#define U560_VSERIAL_AT_TX_INT_MASK  0x100u

#define U560_AMP_CTRL_BASE           0x60206800u
#define U560_AMP_CTRL_SIZE           0x800u

#define U560_CPLOG_TRACE_INT_MASK    0x800u
#define U560_LOGTOOL_CP_IPC_INT_MASK 0x200u

#if ((U560_DRAM_MMU_CACHED_BASE | U560_DRAM_DMA_BASE | U560_DRAM_DMA_END) & (U560_MIB - 1u))
#error "U560 DRAM MMU boundaries must be 1 MiB section aligned"
#endif
#if (U560_DRAM_MMU_CACHED_SIZE + U560_DRAM_DMA_SIZE != U560_AP_DRAM_SIZE)
#error "U560 cached and NC sections must cover the AP allocation exactly"
#endif
#if (U560_AP_LOAD_ADDR < U560_DRAM_CACHED_BASE) || (U560_AP_LOAD_ADDR >= U560_DRAM_CACHED_END)
#error "U560 application load address must be inside cached application memory"
#endif

#if (U560_DRAM_DMA_FIXED_BASE != U560_DRAM_DMA_BASE) || \
    (U560_DRAM_DMA_RUNTIME_END != U560_APDIAG_CP_SHAREMEM_BASE) || \
    (U560_APDIAG_CP_SHAREMEM_END != U560_DRAM_DMA_END)
#error "U560 uncached DRAM DMA subregions must stay contiguous"
#endif

#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#if (U560_DRAM_DMA_FIXED_END + U560_AP_CRASH_RETAINED_SIZE != U560_DRAM_DMA_RUNTIME_BASE)
#error "U560 T4 NC window must be contiguous: fixed, AP crash, then runtime"
#endif
#if (U560_VIRTIO_SHM_BASE < U560_DRAM_CACHED_END) || \
    (U560_VIRTIO_SHM_END > (U560_DRAM_MMU_CACHED_BASE + U560_DRAM_MMU_CACHED_SIZE))
#error "U560 shared payload window must stay inside the cached section span"
#endif
#else
#if (U560_DRAM_DMA_FIXED_END != U560_DRAM_DMA_SHARED_BASE) || \
    (U560_DRAM_DMA_SHARED_END != U560_DRAM_DMA_RUNTIME_BASE)
#error "U560 uncached DRAM DMA subregions must stay contiguous"
#endif
#if (U560_VIRTIO_SHM_BASE < U560_DRAM_DMA_BASE) || (U560_VIRTIO_SHM_END > U560_DRAM_DMA_END)
#error "U560 shared DMA memory window must stay inside the DRAM DMA window"
#endif
#endif

#if (U560_VIRTIO_SHM_BASE != U560_DRAM_DMA_SHARED_BASE) || (U560_VIRTIO_SHM_END != U560_DRAM_DMA_SHARED_END)
#error "U560 virtio shared memory must stay aligned to the shared DMA segment"
#endif

#if (U560_USB_NC_BASE < U560_DRAM_DMA_FIXED_BASE) || (U560_USB_NC_END > U560_DRAM_DMA_FIXED_END)
#error "U560 USB uncached window must stay inside the fixed DRAM DMA segment"
#endif

#if (U560_CA7_RET_CTX_ADDR < U560_DRAM_DMA_FIXED_BASE) || \
    ((U560_CA7_RET_CTX_ADDR + U560_CA7_RET_CTX_SIZE) > U560_DRAM_DMA_FIXED_END)
#error "U560 CA7 retained context must stay inside the fixed DRAM DMA segment"
#endif

#if ((U560_CA7_RET_CTX_ADDR + U560_CA7_RET_CTX_SIZE) > U560_CA7_WAKE_STACK_BOTTOM)
#error "U560 CA7 retained context must stay below the wake stack"
#endif

#if ((U560_CA7_RET_CTX_ADDR + U560_CA7_RET_CTX_SIZE + U560_CA7_RET_CTX_GUARD_SIZE) > U560_CA7_WAKE_STACK_BOTTOM)
#error "U560 CA7 retained guard must stay below the wake stack"
#endif

#if (U560_CA7_WAKE_STACK_BOTTOM < U560_DRAM_DMA_FIXED_BASE)
#error "U560 CA7 wake stack must stay inside the fixed DRAM DMA segment"
#endif

#if (U560_DRAM_DMA_RUNTIME_BASE < U560_VIRTIO_SHM_END) || (U560_DRAM_DMA_RUNTIME_END > U560_DRAM_DMA_END)
#error "U560 uncached runtime pool must stay in the DRAM DMA tail segment"
#endif

#if (U560_APDIAG_CP_SHAREMEM_BASE < U560_DRAM_DMA_RUNTIME_END) || \
    (U560_APDIAG_CP_SHAREMEM_END > U560_DRAM_DMA_END)
#error "U560 APDiag/CP shared memory must stay in the DRAM DMA tail segment"
#endif

#if (U560_DRAM_DMA_RUNTIME_SIZE == 0u)
#error "U560 uncached runtime pool must leave tail capacity after fixed/shared reservations"
#endif

#if (U560_CA7_WAKE_STACK_TOP != U560_DRAM_DMA_FIXED_END)
#error "U560 CA7 wake stack top must stay at the top of the fixed NC segment"
#endif

#if (U560_VIRTIO_NETBUF_MAIN_BASE < U560_VIRTIO_SHM_BASE) || (U560_VIRTIO_NETBUF_MAIN_END > U560_VIRTIO_SHM_END)
#error "U560 MAIN netbuf pool must stay inside the shared DMA netbuf window"
#endif

#if (U560_TOPRAM_VIRTIO_VRING_ACTIVE_END > U560_TOPRAM_VIRTIO_VRING_END) || \
    (U560_TOPRAM_VIRTIO_VRING_END > U560_SDIO_ADMA2_DESC_BASE)
#error "U560 virtio vring reservation overlaps SDIO ADMA"
#endif

#if (U560_RTT_NC_BASE != U560_SDIO_ADMA2_DESC_BASE) || \
    (U560_RTT_NC_END != U560_SDIO_ADMA2_DESC_END)
#error "U560 legacy RTT window must alias the exclusive SDIO ADMA reservation"
#endif

#if (U560_USB_RNDIS_AGGR_BASE < U560_RTT_NC_END) || \
    (U560_USB_RNDIS_AGGR_END > U560_CP_IDLE_STACK_BASE)
#error "U560 USB RNDIS aggregation staging overlaps TOPRAM ownership"
#endif

#if ((U560_MDM_CHAN_DESC_BASE & 63u) != 0u) || \
    (U560_MDM_CHAN_DESC_BASE < 0x602052A0u) || \
    ((U560_MDM_CHAN_DESC_BASE + U560_MDM_CHAN_DESC_SIZE) > U560_VSERIAL_AUX_SHM_BASE)
#error "U560 MDM_CHAN TOPRAM desc must stay 64B aligned between vsleep_state and AUX shm"
#endif

#ifndef __ASSEMBLER__
#ifdef __cplusplus
}
#endif
#endif

#endif /* U560_ADDR_H */
