/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_core.h
Description : USB RNDIS device state and control requests.
History:
***************************************************************************/

#ifndef __USB_CDC_CORE_H_
#define __USB_CDC_CORE_H_

#include <stdint.h>

#include "rndis_protocol.h"
#include "u560_addr.h"
#include "usb_rndis_tx_backend.h"

#define RNDIS_DATA_IN_SZ  512
#define RNDIS_DATA_OUT_SZ RNDIS_MAX_TRANSFER_SIZE
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
#define RNDIS_RX_DMA_COUNT U560_USB_RNDIS_AGGR_RX_BUF_COUNT
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ENABLE == 1)
#define RNDIS_RX_DMA_COUNT 160U
#else
/* Non-zerocopy mode only needs a small rollover cushion for the posted OUT buffer path. */
#define RNDIS_RX_DMA_COUNT 8U
#endif

void usb_rndis_core_init(void);
void usb_rndis_handle_bus_reset(void);
void usb_rndis_handle_disconnect(int from_isr);
void usb_rndis_invalidate_tx(int from_isr);
int usb_rndis_prepare_rx_buffers(void);
uint8_t usb_rndis_handle_ep0_recv(void *pdev);
uint32_t usb_rndis_get_ep0_response_length(void);
void *usb_rndis_get_ep0_response_buffer(void);
void usb_rndis_handle_tx_complete(uint32_t requested_bytes, uint32_t bytes_txed);
uint8_t *usb_rndis_get_rx_dma_buffer(void);
uint8_t *usb_rndis_next_rx_dma_buffer(void);
uint8_t *usb_rndis_complete_rx_dma_buffer(uint32_t rx_len);
void usb_rndis_cancel_rx_dma_buffer(uint8_t *buffer);
void usb_rndis_cancel_rx_dma_buffer_from_isr(uint8_t *buffer);
void usb_rndis_release_rx_dma_buffer(uint8_t *buffer);
void usb_rndis_release_rx_dma_buffer_from_isr(uint8_t *buffer);
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && !U560_USB_RNDIS_TX_SG_ENABLE
/* Two TOPRAM slots first, then two cached HyperRAM overflow slots. */
uint8_t *usb_rndis_tx_slot_buffer(uint32_t index);
#endif
uint32_t usb_rndis_rx_zerocopy_free_count(void);
uint32_t rndis_get_host_max_transfer(void);
int usb_rndis_submit_bulk_out(uint8_t *completed_buffer, uint32_t rx_len);
void usb_rndis_set_usb_ready(int ready);
void usb_rndis_set_host_connected(int connected);
void usb_rndis_notify_connect_state(void *pdev, uint8_t status);
const uint8_t *usb_rndis_get_mac_address(void);
const uint8_t *usb_rndis_get_netif_mac_address(void);
void *get_rndis_usb_rx_buffer(void);
void *get_rndis_notify_buffer(void);
void *get_rndis_encapsulated_recv_buffer(void);
void *get_rndis_encapsulated_snd_buffer(void);
void *get_rndis_hwaddr(void);
void *get_rndis_ipaddr(void);
rndis_state_t *get_rndis_state(void);
void set_rndis_state(rndis_state_t state);
void set_ecm_state(uint8_t state);
uint8_t get_ecm_state(void);

#endif /* __USB_CDC_CORE_H_ */
