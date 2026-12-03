/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_core.c
Description : USB RNDIS device state and control requests.
History:
***************************************************************************/

/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2015 by Sergey Fetisov <fsenok@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include <string.h>

#include "usb_rndis_core.h"
#include "usb_ch9.h"
#include "usb_cdc_handle.h"
#include "rndis_protocol.h"
#include "lwip/pbuf.h"
#include "usb_rndis_netif.h"
#include "platform_config.h"
#include "dw_usbd_core.h"
#include "basic_io.h"
#include "bsp_cache.h"
#include "uni_netbuf.h"
#include "u560_addr.h"
#include "FreeRTOS.h"
#include "task.h"

/*************************************************************************************
   RNDIS specific management functions para
 ************************************************************************************/
#define RNDIS_MTU                1500
#define RNDIS_ETH_HDR            14
#define RNDIS_VENDOR             "BlueWave RNDIS"
#define RNDIS_HWADDR             0x02,0x00,0xBB,0x56,0x00,0x01
#define RNDIS_MAX_MTU_SIZE       RNDIS_MAX_PACKET_SIZE
#define RNDIS_PER_MTU_SIZE       RNDIS_MAX_PACKET_SIZE
#define RNDIS_PER_PKT_MAX_SIZE   1500

#define ETH_HEADER_SIZE             14
#define ETH_MAX_PACKET_SIZE         ETH_HEADER_SIZE + RNDIS_MTU
#define ETH_MIN_PACKET_SIZE         60
#define RNDIS_RX_BUFFER_SIZE        (ETH_MAX_PACKET_SIZE + sizeof(rndis_data_packet_t))

static const uint8_t station_hwaddr[6] = { RNDIS_HWADDR };
static const uint8_t permanent_hwaddr[6] = { RNDIS_HWADDR };
static const uint8_t netif_hwaddr[6] = { 0x20,0x89,0x84,0x6A,0x96,0x00 };
static uint8_t rndis_ip_addr[4]; // rndis client ip addr
static const char *rndis_vendor = RNDIS_VENDOR;

rndis_state_t rndis_state;
uint8_t       is_ecm_Ready =0;
usb_eth_stat_t usb_eth_stat = { 0, 0, 0, 0 };
uint32_t oid_packet_filter = 0x0000000;
extern USB_HANDLE_INFO UsbHandleInfo;
extern volatile uint32_t ulPortInterruptNesting;
static uint8_t rndis_halt_sate;
static uint8_t g_rndis_rx_index;
static uint32_t g_rndis_ep0_response_len;

#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
typedef enum {
    USB_RNDIS_AGGR_BUF_FREE = 0,
    USB_RNDIS_AGGR_BUF_DMA_ACTIVE,
    USB_RNDIS_AGGR_BUF_RX_PENDING,
} usb_rndis_aggr_buf_state_t;

/* The fixed 46 KiB linker region starts at 0x6020EC00, after SDIO ADMA,
 * and ends at the CP idle stack boundary 0x6021A400.
 * SG keeps only 3 RX slots (14 KiB by default) and descriptor slabs.
 * Non-SG is no longer maintained; its 3 RX + 2 TX slots use 8 KiB each.
 * RX owns granules 0..5.
 * Each arm reserves a half-slot pair. Completion keeps only touched granules
 * as RX_PENDING and frees the clean tail in the ISR. Copy TX owns 6..9 and
 * two additional cached HyperRAM slots; RX never borrows TX storage. */
static uint8_t g_rndis_aggr_dma[U560_USB_RNDIS_AGGR_RX_BUF_COUNT +
                              USB_RNDIS_TX_TOPRAM_COPY_SLOTS]
                               [U560_USB_RNDIS_AGGR_BUF_SIZE]
    __attribute__((section(".usb_rndis_aggr"), aligned(64)));
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && !U560_USB_RNDIS_TX_SG_ENABLE
typedef char usb_rndis_tx_copy_slot_size_matches[
    USB_RNDIS_TX_COPY_TRANSFER_BYTES == U560_USB_RNDIS_AGGR_BUF_SIZE ? 1 : -1];
/* Legacy non-SG overflow. Each 8 KiB slot starts/ends on a cache
 * line; the TX task cleans the final send range before publishing READY. */
static uint8_t extendUsbTxBuf[USB_RNDIS_TX_EXTEND_COPY_SLOTS][U560_USB_RNDIS_AGGR_BUF_SIZE]
    __attribute__((section(".bss.usb_tx_extend"), aligned(64)));
#endif
static volatile uint8_t g_rndis_aggr_state[U560_USB_RNDIS_AGGR_GRANULE_COUNT];
/* Granules held by the RX_PENDING run starting at that
 * granule index; written when the run is created, cleared on release. */
static volatile uint8_t g_rndis_aggr_run[U560_USB_RNDIS_AGGR_GRANULE_COUNT];
static volatile int8_t g_rndis_rx_aggr_active = -1;

typedef char usb_rndis_aggr_count_matches_dma_count[
    (U560_USB_RNDIS_AGGR_RX_BUF_COUNT == RNDIS_RX_DMA_COUNT) ? 1 : -1];
typedef char usb_rndis_aggr_transfer_fits_staging[
    (RNDIS_DATA_OUT_SZ <= U560_USB_RNDIS_AGGR_BUF_SIZE) ? 1 : -1];
typedef char usb_rndis_aggr_granules_fill_pool[
    ((U560_USB_RNDIS_AGGR_GRANULE_COUNT * U560_USB_RNDIS_AGGR_GRANULE_SIZE) ==
     (U560_USB_RNDIS_AGGR_BUF_COUNT * U560_USB_RNDIS_AGGR_BUF_SIZE)) ? 1 : -1];
typedef char usb_rndis_aggr_granule_pair_fills_slot[
    ((2U * U560_USB_RNDIS_AGGR_GRANULE_SIZE) ==
     U560_USB_RNDIS_AGGR_BUF_SIZE) ? 1 : -1];

typedef char usb_rndis_aggr_partition_matches_slots[
    ((U560_USB_RNDIS_AGGR_RX_GRANULES >= 2U) &&
     (U560_USB_RNDIS_AGGR_RX_GRANULES == 2U * U560_USB_RNDIS_AGGR_RX_BUF_COUNT) &&
     (U560_USB_RNDIS_AGGR_GRANULE_COUNT == U560_USB_RNDIS_AGGR_RX_GRANULES +
      2U * U560_USB_RNDIS_AGGR_TX_BUF_COUNT) &&
     (U560_USB_RNDIS_TX_SG_ENABLE || U560_USB_RNDIS_AGGR_TX_BUF_COUNT >= 2U)) ? 1 : -1];

static uint8_t *usb_rndis_aggr_granule_ptr(uint32_t granule)
{
    return &g_rndis_aggr_dma[0][0] +
           (granule * U560_USB_RNDIS_AGGR_GRANULE_SIZE);
}

/* Granules actually touched by a transfer of len bytes: 1..2. */
static uint32_t usb_rndis_aggr_dirty_granules(uint32_t len)
{
    uint32_t dirty = (len + U560_USB_RNDIS_AGGR_GRANULE_SIZE - 1U) /
                     U560_USB_RNDIS_AGGR_GRANULE_SIZE;

    if (dirty < 1U) {
        dirty = 1U;
    }
    if (dirty > 2U) {
        dirty = 2U;
    }
    return dirty;
}

static uint32_t usb_rndis_aggr_run_len(uint32_t index)
{
    uint32_t run = g_rndis_aggr_run[index];

    if ((run < 1U) || (run > 2U)) {
        run = 1U;
    }
    return run;
}

static int usb_rndis_aggr_index_from_buffer(const uint8_t *buffer)
{
    uintptr_t base = (uintptr_t)&g_rndis_aggr_dma[0][0];
    uintptr_t addr = (uintptr_t)buffer;
    uintptr_t offset;

    if (buffer == NULL) {
        return -1;
    }
    if ((addr < base) || (addr >= (base + U560_USB_RNDIS_AGGR_SIZE))) {
        return -1;
    }
    offset = addr - base;
    if ((offset % U560_USB_RNDIS_AGGR_GRANULE_SIZE) != 0U) {
        return -1;
    }
    return (int)(offset / U560_USB_RNDIS_AGGR_GRANULE_SIZE);
}

static uint8_t *usb_rndis_aggr_arm_next(void)
{
    uint32_t i;
    uint8_t *buffer = NULL;

    taskENTER_CRITICAL();
    if (g_rndis_rx_aggr_active < 0) {
        for (i = 0U; (i + 1U) < U560_USB_RNDIS_AGGR_RX_GRANULES; i++) {
            if ((g_rndis_aggr_state[i] == USB_RNDIS_AGGR_BUF_FREE) &&
                (g_rndis_aggr_state[i + 1U] == USB_RNDIS_AGGR_BUF_FREE)) {
                g_rndis_aggr_state[i] = USB_RNDIS_AGGR_BUF_DMA_ACTIVE;
                g_rndis_aggr_state[i + 1U] = USB_RNDIS_AGGR_BUF_DMA_ACTIVE;
                g_rndis_rx_aggr_active = (int8_t)i;
                buffer = usb_rndis_aggr_granule_ptr(i);
                break;
            }
        }
    }
    taskEXIT_CRITICAL();
    return buffer;
}

static uint8_t *usb_rndis_aggr_arm_next_from_isr(void)
{
    UBaseType_t saved_mask;
    uint32_t i;
    uint8_t *buffer = NULL;

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if (g_rndis_rx_aggr_active < 0) {
        for (i = 0U; (i + 1U) < U560_USB_RNDIS_AGGR_RX_GRANULES; i++) {
            if ((g_rndis_aggr_state[i] == USB_RNDIS_AGGR_BUF_FREE) &&
                (g_rndis_aggr_state[i + 1U] == USB_RNDIS_AGGR_BUF_FREE)) {
                g_rndis_aggr_state[i] = USB_RNDIS_AGGR_BUF_DMA_ACTIVE;
                g_rndis_aggr_state[i + 1U] = USB_RNDIS_AGGR_BUF_DMA_ACTIVE;
                g_rndis_rx_aggr_active = (int8_t)i;
                buffer = usb_rndis_aggr_granule_ptr(i);
                break;
            }
        }
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
    return buffer;
}

static uint8_t *usb_rndis_aggr_complete_active_from_isr(uint32_t rx_len)
{
    UBaseType_t saved_mask;
    int active;
    uint32_t dirty;
    uint32_t g;
    uint8_t *buffer = NULL;

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    active = g_rndis_rx_aggr_active;
    if ((active >= 0) &&
        (((uint32_t)active + 1U) < U560_USB_RNDIS_AGGR_GRANULE_COUNT) &&
        (g_rndis_aggr_state[active] == USB_RNDIS_AGGR_BUF_DMA_ACTIVE)) {
        dirty = usb_rndis_aggr_dirty_granules(rx_len);
        for (g = (uint32_t)active; g < ((uint32_t)active + dirty); g++) {
            g_rndis_aggr_state[g] = USB_RNDIS_AGGR_BUF_RX_PENDING;
        }
        for (; g < ((uint32_t)active + 2U); g++) {
            g_rndis_aggr_state[g] = USB_RNDIS_AGGR_BUF_FREE;
        }
        g_rndis_aggr_run[active] = (uint8_t)dirty;
        g_rndis_rx_aggr_active = -1;
        buffer = usb_rndis_aggr_granule_ptr((uint32_t)active);
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
    return buffer;
}

static void usb_rndis_aggr_cancel(uint8_t *buffer, int from_isr)
{
    int index = usb_rndis_aggr_index_from_buffer(buffer);

    if ((index < 0) || (index >= (int)U560_USB_RNDIS_AGGR_GRANULE_COUNT)) {
        return;
    }

    if (from_isr != 0) {
        UBaseType_t saved_mask = taskENTER_CRITICAL_FROM_ISR();

        if (g_rndis_rx_aggr_active == index) {
            g_rndis_aggr_state[index] = USB_RNDIS_AGGR_BUF_FREE;
            if (((uint32_t)index + 1U) < U560_USB_RNDIS_AGGR_GRANULE_COUNT) {
                g_rndis_aggr_state[index + 1] = USB_RNDIS_AGGR_BUF_FREE;
            }
            g_rndis_rx_aggr_active = -1;
        } else if (g_rndis_aggr_state[index] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
            uint32_t run = usb_rndis_aggr_run_len((uint32_t)index);
            uint32_t g;

            for (g = (uint32_t)index; g < ((uint32_t)index + run); g++) {
                if (g_rndis_aggr_state[g] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
                    g_rndis_aggr_state[g] = USB_RNDIS_AGGR_BUF_FREE;
                }
            }
            g_rndis_aggr_run[index] = 0U;
        }
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
    } else {
        taskENTER_CRITICAL();
        if (g_rndis_rx_aggr_active == index) {
            g_rndis_aggr_state[index] = USB_RNDIS_AGGR_BUF_FREE;
            if (((uint32_t)index + 1U) < U560_USB_RNDIS_AGGR_GRANULE_COUNT) {
                g_rndis_aggr_state[index + 1] = USB_RNDIS_AGGR_BUF_FREE;
            }
            g_rndis_rx_aggr_active = -1;
        } else if (g_rndis_aggr_state[index] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
            uint32_t run = usb_rndis_aggr_run_len((uint32_t)index);
            uint32_t g;

            for (g = (uint32_t)index; g < ((uint32_t)index + run); g++) {
                if (g_rndis_aggr_state[g] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
                    g_rndis_aggr_state[g] = USB_RNDIS_AGGR_BUF_FREE;
                }
            }
            g_rndis_aggr_run[index] = 0U;
        }
        taskEXIT_CRITICAL();
    }
}

static void usb_rndis_aggr_set_free(uint8_t *buffer)
{
    int index = usb_rndis_aggr_index_from_buffer(buffer);

    if ((index < 0) || (index >= (int)U560_USB_RNDIS_AGGR_GRANULE_COUNT)) {
        return;
    }

    taskENTER_CRITICAL();
    if (g_rndis_aggr_state[index] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
        uint32_t run = usb_rndis_aggr_run_len((uint32_t)index);
        uint32_t g;

        for (g = (uint32_t)index; g < ((uint32_t)index + run); g++) {
            if (g_rndis_aggr_state[g] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
                g_rndis_aggr_state[g] = USB_RNDIS_AGGR_BUF_FREE;
            }
        }
        g_rndis_aggr_run[index] = 0U;
    }
    taskEXIT_CRITICAL();
}

static void usb_rndis_aggr_set_free_from_isr(uint8_t *buffer)
{
    UBaseType_t saved_mask;
    int index = usb_rndis_aggr_index_from_buffer(buffer);

    if ((index < 0) || (index >= (int)U560_USB_RNDIS_AGGR_GRANULE_COUNT)) {
        return;
    }

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if (g_rndis_aggr_state[index] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
        uint32_t run = usb_rndis_aggr_run_len((uint32_t)index);
        uint32_t g;

        for (g = (uint32_t)index; g < ((uint32_t)index + run); g++) {
            if (g_rndis_aggr_state[g] == USB_RNDIS_AGGR_BUF_RX_PENDING) {
                g_rndis_aggr_state[g] = USB_RNDIS_AGGR_BUF_FREE;
            }
        }
        g_rndis_aggr_run[index] = 0U;
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

static void usb_rndis_aggr_rearm_if_idle(void)
{
    uint8_t *buffer;

    if (u560_usb_rndis_netif_is_usb_ready() == 0) {
        return;
    }

    buffer = usb_rndis_aggr_arm_next();
    if (buffer != NULL) {
        if (EpBufferRecv(getUsbDevInstance(), USB_RNDIS_BULK_OUT_EP,
                         buffer, RNDIS_DATA_OUT_SZ) != 0) {
            usb_rndis_cancel_rx_dma_buffer(buffer);
        }
    }
}

static void usb_rndis_aggr_reset(void)
{
    uint32_t i;

    taskENTER_CRITICAL();
    for (i = 0U; i < U560_USB_RNDIS_AGGR_GRANULE_COUNT; i++) {
        g_rndis_aggr_state[i] = USB_RNDIS_AGGR_BUF_FREE;
        g_rndis_aggr_run[i] = 0U;
    }
    g_rndis_rx_aggr_active = -1;
    taskEXIT_CRITICAL();
}

static void usb_rndis_aggr_reset_from_isr(void)
{
    UBaseType_t saved_mask;
    uint32_t i;

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    for (i = 0U; i < U560_USB_RNDIS_AGGR_GRANULE_COUNT; i++) {
        g_rndis_aggr_state[i] = USB_RNDIS_AGGR_BUF_FREE;
        g_rndis_aggr_run[i] = 0U;
    }
    g_rndis_rx_aggr_active = -1;
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && !U560_USB_RNDIS_TX_SG_ENABLE
uint8_t *usb_rndis_tx_slot_buffer(uint32_t index)
{
    if (index < U560_USB_RNDIS_AGGR_TX_BUF_COUNT) {
        return usb_rndis_aggr_granule_ptr(U560_USB_RNDIS_AGGR_RX_GRANULES + 2U * index);
    }
    index -= U560_USB_RNDIS_AGGR_TX_BUF_COUNT;
    return index < 2U ? extendUsbTxBuf[index] : NULL;
}

#endif
#endif

const uint32_t OIDSupportedList[] =
{
    OID_GEN_SUPPORTED_LIST,
    OID_GEN_HARDWARE_STATUS,
    OID_GEN_MEDIA_SUPPORTED,
    OID_GEN_MEDIA_IN_USE,
    OID_GEN_MAXIMUM_FRAME_SIZE,
    OID_GEN_LINK_SPEED,
    OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE,
    OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_VENDOR_DRIVER_VERSION,
    OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_PROTOCOL_OPTIONS,
    OID_GEN_MAC_OPTIONS,
    OID_GEN_MEDIA_CONNECT_STATUS,
    OID_GEN_MAXIMUM_SEND_PACKETS,
    OID_802_3_PERMANENT_ADDRESS,
    OID_802_3_CURRENT_ADDRESS,
    OID_802_3_MULTICAST_LIST,
    OID_802_3_MAXIMUM_LIST_SIZE,
    OID_802_3_MAC_OPTIONS
};

#define OID_LIST_LENGTH (sizeof(OIDSupportedList) / sizeof(*OIDSupportedList))
#define ENC_BUF_SIZE    (OID_LIST_LENGTH * 4 + 32)
#define MAC_OPT NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | \
            NDIS_MAC_OPTION_RECEIVE_SERIALIZED  | \
            NDIS_MAC_OPTION_TRANSFERS_NOT_PEND  | \
            NDIS_MAC_OPTION_NO_LOOPBACK

//USB_NOCACHE_RAM_SECTION __attribute__((aligned(32))) uint8_t notify_report[8];

/* optimize on NTO
 * USB_NOCACHE_RAM_SECTION must store in ocm high performance memory section
 * lower delay asscess memory
 */
#if  (CONFIG_CPTOP_VERSION==0x1)
USB_NOCACHE_RAM_SECTION uint8_t encapsulated_recv_buffer[ENC_BUF_SIZE];
USB_NOCACHE_RAM_SECTION uint8_t encapsulated_snd_buffer[ENC_BUF_SIZE];
#else
//USB_NOCACHE_RAM_SECTION __attribute__((aligned(32))) uint8_t encapsulated_buffer[ENC_BUF_SIZE];
#endif

#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
static uni_netbuf *g_rndis_rx_netbufs[RNDIS_RX_DMA_COUNT];
#else
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE != 1)
__attribute__((section(".dma_uncached"), aligned(4))) uint8_t g_rndis_rx_dma[RNDIS_RX_DMA_COUNT][RNDIS_DATA_OUT_SZ];
#endif
#endif

#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
static void usb_rndis_rx_cache_prepare(uni_netbuf *netbuf)
{
    uint8_t *storage;
    uint32_t storage_len;

    if ((netbuf == NULL) || (uni_netbuf_is_uncached(netbuf) != 0))
    {
        return;
    }

    storage = uni_netbuf_storage(netbuf);
    storage_len = uni_netbuf_storage_size(netbuf);
    /* USB receives a RNDIS message, not a bare Ethernet frame. Keep its
     * general full-packet path coherent if the slot previously came from CP. */
    uni_netbuf_cpu_read_all(netbuf);
    if ((storage != NULL) && (storage_len != 0U))
    {
        bsp_dcache_clean_invalidate_range((uintptr_t)storage, (size_t)storage_len);
        uni_netbuf_note_cache_clean_invalidate(netbuf, storage_len);
    }
}

static void usb_rndis_rx_cache_complete(uni_netbuf *netbuf, uint32_t rx_len)
{
    uint8_t *storage;

    if ((netbuf == NULL) || (uni_netbuf_is_uncached(netbuf) != 0))
    {
        return;
    }

    storage = uni_netbuf_storage(netbuf);
    if ((storage != NULL) && (rx_len != 0U))
    {
        uint32_t invalidate_len = ((uint32_t)U560_USB_RNDIS_RX_DMA_OFFSET + rx_len + 63U) & ~63U;
        if (invalidate_len > uni_netbuf_storage_size(netbuf))
            invalidate_len = uni_netbuf_storage_size(netbuf);
        bsp_dcache_invalidate_range((uintptr_t)storage, (size_t)invalidate_len);
        uni_netbuf_note_cache_invalidate(netbuf, invalidate_len);
    }
}

static uni_netbuf *usb_rndis_rx_netbuf_from_buffer(uint8_t *buffer)
{
    uni_packet_info_t *pkt = (uni_packet_info_t *)uni_netbuf_desc_from_data(buffer);
    return (pkt != NULL) ? uni_netbuf_from_packet(pkt) : NULL;
}

static int usb_rndis_rx_slots_init(void)
{
    uint32_t i;

    for (i = 0U; i < RNDIS_RX_DMA_COUNT; i++)
    {
        if (g_rndis_rx_netbufs[i] != NULL)
        {
            continue;
        }

        g_rndis_rx_netbufs[i] = uni_netbuf_alloc_ex(RNDIS_DATA_OUT_SZ,
                                                    UNI_NETBUF_F_DEVICE_VISIBLE,
                                                    UNI_NETBUF_CLASS_RX_POSTED);
        if (g_rndis_rx_netbufs[i] == NULL)
        {
            io_printf("usb rndis: rx zerocopy alloc failed slot=%lu size=%u\r\n",
                      (unsigned long)i,
                      (unsigned)RNDIS_DATA_OUT_SZ);
            return -1;
        }

        if (uni_netbuf_storage_size(g_rndis_rx_netbufs[i]) <
            ((uint32_t)U560_USB_RNDIS_RX_DMA_OFFSET + RNDIS_DATA_OUT_SZ))
        {
            io_printf("usb rndis: rx zerocopy slot too small slot=%lu cap=%lu need=%lu\r\n",
                      (unsigned long)i,
                      (unsigned long)uni_netbuf_storage_size(g_rndis_rx_netbufs[i]),
                      (unsigned long)((uint32_t)U560_USB_RNDIS_RX_DMA_OFFSET + RNDIS_DATA_OUT_SZ));
            return -1;
        }

        uni_netbuf_set_live_owner(g_rndis_rx_netbufs[i], UNI_NETBUF_OWNER_USB);
    }

    return 0;
}

int usb_rndis_prepare_rx_buffers(void)
{
    return usb_rndis_rx_slots_init();
}

static uint8_t *usb_rndis_rx_acquire_buffer(uint8_t preferred_index)
{
    uint32_t scan;

    for (scan = 0U; scan < RNDIS_RX_DMA_COUNT; scan++)
    {
        uint8_t idx = (uint8_t)((preferred_index + scan) % RNDIS_RX_DMA_COUNT);
        uni_netbuf *netbuf = g_rndis_rx_netbufs[idx];

        if ((netbuf == NULL) || (netbuf->refs != 1U))
        {
            continue;
        }

        g_rndis_rx_index = idx;
        uni_netbuf_reset(netbuf, 0U, 0U);
        usb_rndis_rx_cache_prepare(netbuf);
        return uni_netbuf_storage(netbuf) + U560_USB_RNDIS_RX_DMA_OFFSET;
    }

    io_printf("usb rndis: rx zerocopy slot exhausted\r\n");
    return NULL;
}
#endif

uint32_t usb_rndis_rx_zerocopy_free_count(void)
{
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    uint32_t free_count = 0U;
    uint32_t i;

    for (i = 0U; i < RNDIS_RX_DMA_COUNT; i++)
    {
        uni_netbuf *netbuf = g_rndis_rx_netbufs[i];

        if ((netbuf != NULL) && (netbuf->refs == 1U))
        {
            free_count++;
        }
    }

    return free_count;
#else
    return RNDIS_RX_DMA_COUNT;
#endif
}

static void usb_rndis_reset_runtime_state(int from_isr)
{
    memset(&usb_eth_stat, 0, sizeof(usb_eth_stat));
    memset(&UsbHandleInfo.notify_report[0], 0, sizeof(UsbHandleInfo.notify_report));
    memset(&UsbHandleInfo.encapsulated_buffer[0], 0, sizeof(UsbHandleInfo.encapsulated_buffer));
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    if (from_isr != 0) {
        usb_rndis_aggr_reset_from_isr();
    } else {
        usb_rndis_aggr_reset();
    }
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE != 1)
    memset(&g_rndis_rx_dma[0][0], 0, sizeof(g_rndis_rx_dma));
#endif
    UsbHandleInfo.notify_report[0] = 0x1;
    rndis_state = rndis_uninitialized;
    rndis_halt_sate = 0;
    oid_packet_filter = 0;
    is_ecm_Ready = 0;
    g_rndis_rx_index = 0;
    g_rndis_ep0_response_len = 0;
    RndisHandleInfo.packet_filter = 0;
    RndisHandleInfo.txMaxTransferPktNum = 0;
    RndisHandleInfo.hostMaxTransferSize = 0U;
    RndisHandleInfo.encapsulated_recvbuf = get_rndis_encapsulated_recv_buffer();
    RndisHandleInfo.encapsulated_sndbuf = get_rndis_encapsulated_snd_buffer();
    usb_rndis_set_usb_ready(0);
    usb_rndis_set_host_connected(0);
    u560_usb_rndis_netif_tx_stopped(from_isr);
}

/**************************************************************************
   RNDIS specific management functions define
 **************************************************************************/
void rndis_query_cmplt32(void *pDev ,int status, uint32_t data)
{
    rndis_query_cmplt_t *c;

#if  (CONFIG_CPTOP_VERSION==0x1)
    memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
    c = (rndis_query_cmplt_t *)encapsulated_snd_buffer;
#else
    c = (rndis_query_cmplt_t *)UsbHandleInfo.encapsulated_buffer;
#endif

    c->MessageType = REMOTE_NDIS_QUERY_CMPLT;
    c->MessageLength = sizeof(rndis_query_cmplt_t) + 4;
    c->InformationBufferLength = 4;
    c->InformationBufferOffset = 16;
    c->Status = status;
    *(uint32_t *)(c + 1) = data;
    g_rndis_ep0_response_len = c->MessageLength;

    EpBufferSend(pDev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);

}

void rndis_query_cmplt(void *pDev ,int status, const void *data, int size)
{
    rndis_query_cmplt_t *c;

#if  (CONFIG_CPTOP_VERSION==0x1)
    memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
    c = (rndis_query_cmplt_t *)encapsulated_snd_buffer;
#else
    c = (rndis_query_cmplt_t *)UsbHandleInfo.encapsulated_buffer;
#endif

    c->MessageType = REMOTE_NDIS_QUERY_CMPLT;
    c->MessageLength = sizeof(rndis_query_cmplt_t) + size;
    c->InformationBufferLength = size;
    c->InformationBufferOffset = 16;
    c->Status = status;
    if ((data != NULL) && (size != 0))
    {
        memcpy(c + 1, data, size);
    }
    g_rndis_ep0_response_len = c->MessageLength;

    EpBufferSend(pDev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);
}


void rndis_query(void  *pdev)
{
#if  (CONFIG_CPTOP_VERSION==0x1)
    rndis_query_msg_t * encapsulatedBuf = (rndis_query_msg_t *)encapsulated_recv_buffer;
#else
    rndis_query_msg_t * encapsulatedBuf = (rndis_query_msg_t *)UsbHandleInfo.encapsulated_buffer;
#endif

    switch (encapsulatedBuf->Oid)
    {
        case OID_GEN_SUPPORTED_LIST:         rndis_query_cmplt(pdev,RNDIS_STATUS_SUCCESS, OIDSupportedList, 4 * OID_LIST_LENGTH); return;
        case OID_GEN_VENDOR_DRIVER_VERSION:  rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0x00001000);  return;
        case OID_802_3_CURRENT_ADDRESS:      rndis_query_cmplt(pdev,RNDIS_STATUS_SUCCESS, &station_hwaddr, 6); return;
        case OID_802_3_PERMANENT_ADDRESS:    rndis_query_cmplt(pdev,RNDIS_STATUS_SUCCESS, &permanent_hwaddr, 6); return;
        case OID_GEN_MEDIA_SUPPORTED:        rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, NDIS_MEDIUM_802_3); return;
        case OID_GEN_MEDIA_IN_USE:           rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, NDIS_MEDIUM_802_3); return;
        case OID_GEN_PHYSICAL_MEDIUM:        rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, NDIS_MEDIUM_802_3); return;
        case OID_GEN_HARDWARE_STATUS:        rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0); return;
        case OID_GEN_LINK_SPEED:             rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, RNDIS_LINK_SPEED/100); return;
        case OID_GEN_VENDOR_ID:              rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0x00FFFFFF); return;
        case OID_GEN_VENDOR_DESCRIPTION:     rndis_query_cmplt(pdev,RNDIS_STATUS_SUCCESS, rndis_vendor, strlen(rndis_vendor) + 1); return;
        case OID_GEN_CURRENT_PACKET_FILTER:  rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, oid_packet_filter); return;
        case OID_GEN_MAXIMUM_FRAME_SIZE:     rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, ETH_MAX_PACKET_SIZE - ETH_HEADER_SIZE); return;
        case OID_GEN_MAXIMUM_TOTAL_SIZE:     rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, ETH_MAX_PACKET_SIZE + RNDIS_HEADER_SIZE); return;
        case OID_GEN_TRANSMIT_BLOCK_SIZE:    rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, ETH_MAX_PACKET_SIZE); return;
        case OID_GEN_RECEIVE_BLOCK_SIZE:     rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, ETH_MAX_PACKET_SIZE); return;
        case OID_GEN_RNDIS_CONFIG_PARAMETER: rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0); return;
        case OID_802_3_MAXIMUM_LIST_SIZE:    rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 1); return;
        case OID_802_3_MULTICAST_LIST:       rndis_query_cmplt32(pdev,RNDIS_STATUS_NOT_SUPPORTED, 0); return;
        case OID_802_3_MAC_OPTIONS:          rndis_query_cmplt32(pdev,RNDIS_STATUS_NOT_SUPPORTED, 0); return;
        case OID_GEN_MAC_OPTIONS:            rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, /*MAC_OPT*/ 0); return;
        case OID_802_3_RCV_ERROR_ALIGNMENT:  rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0); return;
        case OID_802_3_XMIT_ONE_COLLISION:   rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0); return;
        case OID_802_3_XMIT_MORE_COLLISIONS: rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0); return;
        case OID_GEN_XMIT_OK:                rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, usb_eth_stat.txok); return;
        case OID_GEN_RCV_OK:                 rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, usb_eth_stat.rxok); return;
        case OID_GEN_RCV_ERROR:              rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, usb_eth_stat.rxbad); return;
        case OID_GEN_XMIT_ERROR:             rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, usb_eth_stat.txbad); return;
        case OID_GEN_RCV_NO_BUFFER:          rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, 0); return;
        case OID_GEN_MEDIA_CONNECT_STATUS:
        {
            if (UsbHandleInfo.xUsbInitState)
            {
                extern int prvIsFactoryMode(void);
                if (1 == prvIsFactoryMode())
                {
                    rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, NDIS_MEDIA_STATE_DISCONNECTED);
                }
                else
                {
                    rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, NDIS_MEDIA_STATE_CONNECTED);
                }
            }
            else
                rndis_query_cmplt32(pdev,RNDIS_STATUS_SUCCESS, NDIS_MEDIA_STATE_DISCONNECTED);
            return;
        }
        default:                             rndis_query_cmplt(pdev,RNDIS_STATUS_FAILURE, NULL, 0); return;
    }
}


void rndis_handle_config_parm(const char *data, int keyoffset, int valoffset, int keylen, int vallen)
{
    (void)data;
    (void)keyoffset;
    (void)valoffset;
    (void)keylen;
    (void)vallen;
}

void rndis_packetFilter(uint32_t newfilter)
{
    (void)newfilter;
}

#define INFBUF ((uint32_t *)((uint8_t *)&(m->RequestId) + m->InformationBufferOffset))
#define CFGBUF ((rndis_config_parameter_t *) INFBUF)
#define PARMNAME  ((uint8_t *)CFGBUF + CFGBUF->ParameterNameOffset)
#define PARMVALUE ((uint8_t *)CFGBUF + CFGBUF->ParameterValueOffset)
#define PARMVALUELENGTH CFGBUF->ParameterValueLength
#define PARM_NAME_LENGTH 25 /* Maximum parameter name length */

void rndis_handle_set_msg(void  *pdev)
{
    rndis_set_cmplt_t *c;
    rndis_set_msg_t *m;
    rndis_Oid_t oid;

#if  (CONFIG_CPTOP_VERSION==0x1)
    c = (rndis_set_cmplt_t *)encapsulated_snd_buffer;
    m = (rndis_set_msg_t *)encapsulated_recv_buffer;
    memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
#else
    c = (rndis_set_cmplt_t *)UsbHandleInfo.encapsulated_buffer;
    m = (rndis_set_msg_t *)UsbHandleInfo.encapsulated_buffer;
#endif

    oid = m->Oid;
    c->MessageType = REMOTE_NDIS_SET_CMPLT;
    c->MessageLength = sizeof(rndis_set_cmplt_t);
    c->Status = RNDIS_STATUS_SUCCESS;

    switch (oid)
    {
        /* Parameters set up in 'Advanced' tab */
        case OID_GEN_RNDIS_CONFIG_PARAMETER:
        {
            rndis_config_parameter_t *p;
            char *ptr = (char *)m;
            ptr += sizeof(rndis_generic_msg_t);
            ptr += m->InformationBufferOffset;
            p = (rndis_config_parameter_t *)ptr;
            rndis_handle_config_parm(ptr, p->ParameterNameOffset, p->ParameterValueOffset, p->ParameterNameLength, p->ParameterValueLength);
            break;
        }
        case OID_GEN_CURRENT_PACKET_FILTER:  /* Mandatory general OIDs */
        {
            oid_packet_filter = *INFBUF;
            RndisHandleInfo.packet_filter = oid_packet_filter;
            io_printf("usb rndis: packet_filter=0x%08x\r\n", oid_packet_filter);
            if (oid_packet_filter)
            {
                rndis_packetFilter(oid_packet_filter);
                rndis_state = rndis_data_initialized;
                usb_rndis_set_host_connected(1);
            }
            else
            {
                rndis_state = rndis_initialized;
                usb_rndis_set_host_connected(0);
            }
            break;
        }
        case OID_GEN_CURRENT_LOOKAHEAD:
            break;

        case OID_GEN_PROTOCOL_OPTIONS:
            break;

        case OID_802_3_MULTICAST_LIST: /* Mandatory 802_3 OIDs */
            break;

        /* Power Managment: fails for now */
        case OID_PNP_ADD_WAKE_UP_PATTERN:
        case OID_PNP_REMOVE_WAKE_UP_PATTERN:
        case OID_PNP_ENABLE_WAKE_UP:
        default:
        {
            c->Status = RNDIS_STATUS_FAILURE;
            break;
        }
    }

    /* c->MessageID is same as before */
    g_rndis_ep0_response_len = c->MessageLength;
    EpBufferSend(pdev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);
    return;
}


void rndis_record_max_transfer_packet_num(rndis_initialize_msg_t* encapsulatedBuf)
{
    USB_RNDIS_HANDLE_INFO *rndisinfo = (USB_RNDIS_HANDLE_INFO *)getRndisHandleInfoPtr();
    rndisinfo->hostMaxTransferSize = encapsulatedBuf->MaxTransferSize;
    rndisinfo->txMaxTransferPktNum=((encapsulatedBuf->MaxTransferSize)/(RNDIS_PER_PKT_MAX_SIZE));
}

uint32_t rndis_get_host_max_transfer(void)
{
    return RndisHandleInfo.hostMaxTransferSize;
}

/****************************************************************************/
/**
* This function is rndis controll EP msg handler
*
* @param    CallBackRef is pointer to Usb_DevData instance.
*
* @return   None
*
*****************************************************************************/
uint8_t usb_rndis_handle_ep0_recv(void  *pdev)
{
#if  (CONFIG_CPTOP_VERSION==0x1)
    rndis_generic_msg_t * encapsulatedBuf = (rndis_generic_msg_t *)encapsulated_recv_buffer;
#else
    rndis_generic_msg_t * encapsulatedBuf = (rndis_generic_msg_t *)UsbHandleInfo.encapsulated_buffer;
#endif
#ifdef CH9_DEBUG
    io_printf("usb_rndis_handle_ep0_recv MessageType=%d\r\n",encapsulatedBuf->MessageType);
#endif
    switch (encapsulatedBuf->MessageType)
    {
        case REMOTE_NDIS_INITIALIZE_MSG:
        {
            rndis_record_max_transfer_packet_num((rndis_initialize_msg_t*)encapsulatedBuf);
            rndis_initialize_cmplt_t *m;
#ifdef CH9_DEBUG
            io_printf("REMOTE_NDIS_INITIALIZE_MSG\r\n");
#endif
#if  (CONFIG_CPTOP_VERSION==0x1)
            memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
            m = ((rndis_initialize_cmplt_t *)encapsulated_snd_buffer);
#else
            m = ((rndis_initialize_cmplt_t *)UsbHandleInfo.encapsulated_buffer);
#endif
            /* m->MessageID is same as before */
            m->MessageType = REMOTE_NDIS_INITIALIZE_CMPLT;
            m->MessageLength = sizeof(rndis_initialize_cmplt_t);
            m->MajorVersion = RNDIS_MAJOR_VERSION;
            m->MinorVersion = RNDIS_MINOR_VERSION;
            /* A successful INIT must support a full advertised Ethernet frame
             * and our conservative one-byte short-packet reserve. */
            m->Status = rndis_get_host_max_transfer() >=
                RNDIS_HEADER_SIZE + RNDIS_MAX_ETH_FRAME_SIZE + 1U ?
                RNDIS_STATUS_SUCCESS : RNDIS_STATUS_INVALID_DATA;
            m->DeviceFlags = RNDIS_DF_CONNECTIONLESS;
            m->Medium = RNDIS_MEDIUM_802_3;
            m->MaxPacketsPerTransfer = RNDIS_MAX_TRANSFER_PACKETS;
            m->MaxTransferSize = rndis_get_host_max_transfer() < RNDIS_MAX_TRANSFER_SIZE ?
                rndis_get_host_max_transfer() : RNDIS_MAX_TRANSFER_SIZE;
            //m->MaxPacketsPerTransfer = 10;  // same to phone
            //m->MaxTransferSize = 15800;     // same to phone
            m->PacketAlignmentFactor = 2; // RNDIS FRAME algined 4 bytes
            m->AfListOffset = 0;
            m->AfListSize = 0;
            rndis_state = m->Status == RNDIS_STATUS_SUCCESS ?
                rndis_initialized : rndis_uninitialized;
            rndis_halt_sate = 0;
            g_rndis_ep0_response_len = m->MessageLength;
            EpBufferSend(pdev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);
            break;
        }

        case REMOTE_NDIS_QUERY_MSG:
        {
#ifdef CH9_DEBUG
            io_printf("REMOTE_NDIS_QUERY_MSG\r\n");
#endif
            rndis_query(pdev);
            break;
        }

        case REMOTE_NDIS_SET_MSG:
        {
#ifdef CH9_DEBUG
            io_printf("REMOTE_NDIS_SET_MSG\r\n");
#endif
            rndis_handle_set_msg(pdev);
            break;
        }

        case REMOTE_NDIS_RESET_MSG:
        {
            rndis_reset_cmplt_t * m;
            uint32_t reset_packet_filter = oid_packet_filter;
#ifdef CH9_DEBUG
            io_printf("REMOTE_NDIS_RESET_MSG\r\n");
#endif
            io_printf("usb rndis: reset msg packet_filter=0x%08x\r\n", reset_packet_filter);
#if  (CONFIG_CPTOP_VERSION==0x1)
            memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
            m = ((rndis_reset_cmplt_t *)encapsulated_snd_buffer);
#else
            m = ((rndis_reset_cmplt_t *)UsbHandleInfo.encapsulated_buffer);
#endif
            RndisHandleInfo.packet_filter = reset_packet_filter;
            if (reset_packet_filter != 0U) {
                rndis_state = rndis_data_initialized;
                usb_rndis_set_host_connected(1);
            } else {
                rndis_state = rndis_initialized;
                usb_rndis_set_host_connected(0);
            }
            m->MessageType = REMOTE_NDIS_RESET_CMPLT;
            m->MessageLength = sizeof(rndis_reset_cmplt_t);
            m->Status = RNDIS_STATUS_SUCCESS;
            m->AddressingReset = 0;
            g_rndis_ep0_response_len = m->MessageLength;
            EpBufferSend(pdev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);
            break;
        }

        case REMOTE_NDIS_KEEPALIVE_MSG:
        {
#ifdef CH9_DEBUG
            io_printf("REMOTE_NDIS_KEEPALIVE_MSG\r\n");
#endif
            if (rndis_halt_sate == 1)
            {
                rndis_halt_sate = 0;
            }

            //io_printf("rndis recv keep alive msg\n");
            if ((uint16_t)Get_Usb_Os_Plat() == 0)
            {
                usbd_send_msg_to_admin(USBD_EVENT_TYPE_RNDIS_KEEP_ALIVE);
            }

            rndis_keepalive_cmplt_t * m;

#if  (CONFIG_CPTOP_VERSION==0x1)
            memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
            m = (rndis_keepalive_cmplt_t *)encapsulated_snd_buffer;
#else
            m = (rndis_keepalive_cmplt_t *)UsbHandleInfo.encapsulated_buffer;
#endif
            m->MessageType = REMOTE_NDIS_KEEPALIVE_CMPLT;
            m->MessageLength = sizeof(rndis_keepalive_cmplt_t);
            m->Status = RNDIS_STATUS_SUCCESS;
            g_rndis_ep0_response_len = m->MessageLength;

            /* We have data to send back */
            EpBufferSend(pdev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);
            break;
        }

        case REMOTE_NDIS_HALT_MSG:
        {
#ifdef CH9_DEBUG
            io_printf("REMOTE_NDIS_HALT_MSG\r\n");
#endif
            io_printf("usb rndis: halt msg\r\n");
            rndis_halt_sate = 1;
            rndis_state = rndis_uninitialized;
            oid_packet_filter = 0;
            RndisHandleInfo.packet_filter = 0;
            usb_rndis_set_host_connected(0);

            if ((uint16_t)Get_Usb_Os_Plat() == 0)
            {
                usbd_send_msg_to_admin(USBD_EVENT_TYPE_RNDIS_HALT);
            }

            io_printf("rndis halt msg\n");
            return 1;
        }

        default:
            break;
    }

    return 0;
}

uint32_t usb_rndis_get_ep0_response_length(void)
{
    return g_rndis_ep0_response_len;
}

void *usb_rndis_get_ep0_response_buffer(void)
{
    return get_rndis_encapsulated_snd_buffer();
}

void * get_rndis_notify_buffer()
{
    return (void *)UsbHandleInfo.notify_report;
}

void * get_rndis_encapsulated_recv_buffer()
{
#if  (CONFIG_CPTOP_VERSION==0x1)
    return (void *)encapsulated_recv_buffer;
#else
    return (void *)UsbHandleInfo.encapsulated_buffer;
#endif
}

void * get_rndis_encapsulated_snd_buffer()
{
#if  (CONFIG_CPTOP_VERSION==0x1)
    return (void *)encapsulated_snd_buffer;
#else
    return (void *)UsbHandleInfo.encapsulated_buffer;
#endif
}

void * get_rndis_hwaddr()
{
    return (void *)permanent_hwaddr;
}

void * get_rndis_ipaddr()
{
    return (void *)rndis_ip_addr;
}

void notify_rndis_connect_state(void *pdev,uint8_t status)
{
    rndis_indicate_status_t * m;

#if  (CONFIG_CPTOP_VERSION==0x1)
    memcpy(encapsulated_snd_buffer,encapsulated_recv_buffer,sizeof(encapsulated_recv_buffer));
    m = ((rndis_indicate_status_t *)encapsulated_snd_buffer);
#else
    m = ((rndis_indicate_status_t *)UsbHandleInfo.encapsulated_buffer);
#endif

    m->MessageType = REMOTE_NDIS_INDICATE_STATUS_MSG;
    m->MessageLength = sizeof(rndis_indicate_status_t);
    if(0==status)
    {
        m->Status = RNDIS_STATUS_MEDIA_DISCONNECT;
        if(rndis_state==rndis_data_initialized)
        {
            set_rndis_state(rndis_data_suspend);
        }
    }
    else
    {
        m->Status = RNDIS_STATUS_MEDIA_CONNECT;
        if(rndis_state==rndis_data_suspend)
        {
            set_rndis_state(rndis_data_initialized);
        }
    }

    m->StatusBufferLength = 0;
    m->StatusBufferOffset = 0;
    g_rndis_ep0_response_len = m->MessageLength;
    EpBufferSend(pdev,USB_RNDIS_IRQ_EP,UsbHandleInfo.notify_report, 8);
}

void usb_rndis_notify_connect_state(void *pdev, uint8_t status)
{
    notify_rndis_connect_state(pdev, status);
}

rndis_state_t * get_rndis_state()
{
    return &rndis_state;
}
void set_rndis_state(rndis_state_t state)
{
    rndis_state =state;
    return;
}
void set_ecm_state(uint8_t bIsEcmReady)
{
    is_ecm_Ready=bIsEcmReady;
    return;
}
uint8_t get_ecm_state()
{
    return is_ecm_Ready;
}

void usb_rndis_core_init(void)
{
    memset(&rndis_ip_addr[0], 0, sizeof(rndis_ip_addr));
    usb_rndis_reset_runtime_state(0);
}

void usb_rndis_handle_bus_reset(void)
{
    usb_rndis_reset_runtime_state(1);
}

void usb_rndis_handle_disconnect(int from_isr)
{
    usb_rndis_reset_runtime_state((from_isr != 0) ? 1 : 0);
}

void usb_rndis_handle_tx_complete(uint32_t requested_bytes, uint32_t bytes_txed)
{
    u560_usb_rndis_netif_tx_complete_from_isr(requested_bytes, bytes_txed);
}

void usb_rndis_invalidate_tx(int from_isr)
{
    u560_usb_rndis_netif_invalidate_tx(from_isr);
}

uint8_t *usb_rndis_get_rx_dma_buffer(void)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    if (ulPortInterruptNesting != 0UL) {
        return usb_rndis_aggr_arm_next_from_isr();
    }
    return usb_rndis_aggr_arm_next();
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    return usb_rndis_rx_acquire_buffer(g_rndis_rx_index);
#else
    return g_rndis_rx_dma[g_rndis_rx_index];
#endif
}

uint8_t *usb_rndis_next_rx_dma_buffer(void)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    return usb_rndis_aggr_arm_next_from_isr();
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    return usb_rndis_rx_acquire_buffer((uint8_t)((g_rndis_rx_index + 1U) % RNDIS_RX_DMA_COUNT));
#else
    g_rndis_rx_index = (uint8_t)((g_rndis_rx_index + 1U) % RNDIS_RX_DMA_COUNT);
    return g_rndis_rx_dma[g_rndis_rx_index];
#endif
}

uint8_t *usb_rndis_complete_rx_dma_buffer(uint32_t rx_len)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    return usb_rndis_aggr_complete_active_from_isr(rx_len);
#else
    (void)rx_len;
    return usb_rndis_get_rx_dma_buffer();
#endif
}

void usb_rndis_cancel_rx_dma_buffer(uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    usb_rndis_aggr_cancel(buffer, 0);
#else
    (void)buffer;
#endif
}

void usb_rndis_cancel_rx_dma_buffer_from_isr(uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    usb_rndis_aggr_cancel(buffer, 1);
#else
    (void)buffer;
#endif
}

void usb_rndis_release_rx_dma_buffer(uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    usb_rndis_aggr_set_free(buffer);
    usb_rndis_aggr_rearm_if_idle();
#else
    (void)buffer;
#endif
}

void usb_rndis_release_rx_dma_buffer_from_isr(uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    usb_rndis_aggr_set_free_from_isr(buffer);
#else
    (void)buffer;
#endif
}

int usb_rndis_submit_bulk_out(uint8_t *completed_buffer, uint32_t rx_len)
{
    if ((rx_len != 0U) && (completed_buffer != NULL)) {
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
        uni_netbuf *netbuf = usb_rndis_rx_netbuf_from_buffer(completed_buffer);
        if (netbuf != NULL)
        {
            usb_rndis_rx_cache_complete(netbuf, rx_len);
        }
#endif
        return u560_usb_rndis_netif_rx_submit(completed_buffer, rx_len);
    }
    return -1;
}

void usb_rndis_set_usb_ready(int ready)
{
    u560_usb_rndis_netif_set_usb_ready(ready);
}

void usb_rndis_set_host_connected(int connected)
{
    u560_usb_rndis_netif_set_host_connected(connected);
}

const uint8_t *usb_rndis_get_mac_address(void)
{
    return station_hwaddr;
}

const uint8_t *usb_rndis_get_netif_mac_address(void)
{
    return netif_hwaddr;
}

void *get_rndis_usb_rx_buffer(void)
{
    return usb_rndis_get_rx_dma_buffer();
}
