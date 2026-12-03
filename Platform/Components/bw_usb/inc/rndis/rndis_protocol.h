/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : rndis_protocol.h
Description : Remote NDIS protocol definitions.
History:
***************************************************************************/

#ifndef U560_USB_RNDIS_PROTOCOL_H
#define U560_USB_RNDIS_PROTOCOL_H

#include <stdint.h>

#include "ndis.h"

#define RNDIS_MAJOR_VERSION               1U
#define RNDIS_MINOR_VERSION               0U

#ifndef U560_USB_RNDIS_RX_ZEROCOPY_ENABLE
#define U560_USB_RNDIS_RX_ZEROCOPY_ENABLE 0
#endif

#ifndef U560_USB_RNDIS_RX_AGGR_PERF_ENABLE
#define U560_USB_RNDIS_RX_AGGR_PERF_ENABLE 0
#endif

#ifndef U560_USB_RNDIS_TX_AGGR_ENABLE
#define U560_USB_RNDIS_TX_AGGR_ENABLE 0
#endif

#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
/* TOPRAM staging is an aggregate buffer; packet data is copied onward. */
#define U560_USB_RNDIS_RX_DMA_OFFSET      0U
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ENABLE == 1)
/*
 * Align RNDIS Ethernet payload at UNI_NETBUF_FRONT_PAD + virtio-net hdr(12)
 * so the AMP virtio TX path can reuse the same uni_netbuf without memmove.
 * Current slot size is 1664 bytes, so 96-byte DMA offset leaves 1568 bytes
 * for the received RNDIS frame, enough for single-packet UL use.
 */
#define U560_USB_RNDIS_RX_DMA_OFFSET      96U
#else
#define U560_USB_RNDIS_RX_DMA_OFFSET      0U
#endif

#define RNDIS_MAX_ETH_FRAME_SIZE          1514U
#define RNDIS_HEADER_SIZE                 44U
#define RNDIS_MAX_PACKET_SIZE             1664U
#ifndef U560_USB_RNDIS_TX_SG_ENABLE
#define U560_USB_RNDIS_TX_SG_ENABLE 0
#endif
/* Match the board's RX slot layout in every translation unit. */
#ifndef U560_USB_RNDIS_RX_AGGR_14K_ENABLE
#define U560_USB_RNDIS_RX_AGGR_14K_ENABLE U560_USB_RNDIS_TX_SG_ENABLE
#endif
#if U560_USB_RNDIS_RX_AGGR_14K_ENABLE && !U560_USB_RNDIS_TX_SG_ENABLE
#error "14 KiB RX aggregation requires the SG backend"
#endif
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
/* RX parser depth and advertised MaxPacketsPerTransfer. TX is independently
 * bounded by negotiated bytes, not this packet count. */
#if U560_USB_RNDIS_RX_AGGR_14K_ENABLE
#define RNDIS_MAX_TRANSFER_PACKETS        9U
#define RNDIS_MAX_TRANSFER_SIZE           0x3800U
#else
/* Non-SG is no longer maintained; keep its legacy footprint small. */
#define RNDIS_MAX_TRANSFER_PACKETS        5U
#define RNDIS_MAX_TRANSFER_SIZE           0x2000U
#endif
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ENABLE == 1)
#define RNDIS_MAX_TRANSFER_PACKETS        1U
#define RNDIS_MAX_TRANSFER_SIZE           (RNDIS_MAX_PACKET_SIZE - U560_USB_RNDIS_RX_DMA_OFFSET)
#else
#define RNDIS_MAX_TRANSFER_PACKETS        16U
#define RNDIS_MAX_TRANSFER_SIZE           (RNDIS_MAX_PACKET_SIZE * RNDIS_MAX_TRANSFER_PACKETS)
#endif
/* RNDIS OID_GEN_LINK_SPEED is reported in 100 bps units by usb_rndis_core.c.
 * This value is informational for the host UI; it does not change real USB
 * throughput or endpoint scheduling.
 */
#define RNDIS_LINK_SPEED                  480000000U

#define RNDIS_STATUS_SUCCESS              0x00000000U
#define RNDIS_STATUS_FAILURE              0xC0000001U
#define RNDIS_STATUS_INVALID_DATA         0xC0010015U
#define RNDIS_STATUS_NOT_SUPPORTED        0xC00000BBU
#define RNDIS_STATUS_MEDIA_CONNECT        0x4001000BU
#define RNDIS_STATUS_MEDIA_DISCONNECT     0x4001000CU

#define REMOTE_NDIS_PACKET_MSG            0x00000001U
#define REMOTE_NDIS_INITIALIZE_MSG        0x00000002U
#define REMOTE_NDIS_HALT_MSG              0x00000003U
#define REMOTE_NDIS_QUERY_MSG             0x00000004U
#define REMOTE_NDIS_SET_MSG               0x00000005U
#define REMOTE_NDIS_RESET_MSG             0x00000006U
#define REMOTE_NDIS_INDICATE_STATUS_MSG   0x00000007U
#define REMOTE_NDIS_KEEPALIVE_MSG         0x00000008U

#define REMOTE_NDIS_INITIALIZE_CMPLT      0x80000002U
#define REMOTE_NDIS_QUERY_CMPLT           0x80000004U
#define REMOTE_NDIS_SET_CMPLT             0x80000005U
#define REMOTE_NDIS_RESET_CMPLT           0x80000006U
#define REMOTE_NDIS_KEEPALIVE_CMPLT       0x80000008U

#define RNDIS_DF_CONNECTIONLESS           0x00000001U
#define RNDIS_MEDIUM_802_3                0x00000000U

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
} rndis_generic_msg_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t MajorVersion;
    uint32_t MinorVersion;
    uint32_t MaxTransferSize;
} rndis_initialize_msg_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t Status;
    uint32_t MajorVersion;
    uint32_t MinorVersion;
    uint32_t DeviceFlags;
    uint32_t Medium;
    uint32_t MaxPacketsPerTransfer;
    uint32_t MaxTransferSize;
    uint32_t PacketAlignmentFactor;
    uint32_t AfListOffset;
    uint32_t AfListSize;
} rndis_initialize_cmplt_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t Oid;
    uint32_t InformationBufferLength;
    uint32_t InformationBufferOffset;
    uint32_t DeviceVcHandle;
} rndis_query_msg_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t Status;
    uint32_t InformationBufferLength;
    uint32_t InformationBufferOffset;
} rndis_query_cmplt_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t Oid;
    uint32_t InformationBufferLength;
    uint32_t InformationBufferOffset;
    uint32_t DeviceVcHandle;
} rndis_set_msg_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t Status;
} rndis_set_cmplt_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t Status;
    uint32_t AddressingReset;
} rndis_reset_cmplt_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
} rndis_keepalive_msg_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t RequestId;
    uint32_t Status;
} rndis_keepalive_cmplt_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t Status;
    uint32_t StatusBufferLength;
    uint32_t StatusBufferOffset;
} rndis_indicate_status_t;

typedef struct {
    uint32_t MessageType;
    uint32_t MessageLength;
    uint32_t DataOffset;
    uint32_t DataLength;
    uint32_t OOBDataOffset;
    uint32_t OOBDataLength;
    uint32_t NumOOBDataElements;
    uint32_t PerPacketInfoOffset;
    uint32_t PerPacketInfoLength;
    uint32_t DeviceVcHandle;
    uint32_t Reserved;
} rndis_data_packet_t;

typedef uint32_t rndis_Oid_t;

typedef struct {
    uint32_t ParameterNameOffset;
    uint32_t ParameterNameLength;
    uint32_t ParameterType;
    uint32_t ParameterValueOffset;
    uint32_t ParameterValueLength;
} rndis_config_parameter_t;

typedef enum rnids_state_e {
    rndis_uninitialized,
    rndis_initialized,
    rndis_data_initialized,
    rndis_data_suspend
} rndis_state_t;

typedef struct {
    uint32_t txok;
    uint32_t rxok;
    uint32_t txbad;
    uint32_t rxbad;
} usb_eth_stat_t;

#endif
