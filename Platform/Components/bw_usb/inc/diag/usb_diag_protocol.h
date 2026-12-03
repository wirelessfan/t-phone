/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_protocol.h
Description : USB diagnostic protocol definitions.
History:
***************************************************************************/

#ifndef U560_USB_DIAG_PROTOCOL_H
#define U560_USB_DIAG_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define USB_DIAG_LEGACY_A_OPEN 0x4E45504FU
#define USB_DIAG_LEGACY_A_CLSE 0x45534C43U
#define USB_DIAG_LEGACY_A_WRTE 0x45545257U
#define USB_DIAG_LEGACY_PRIMARY_PLAT 7U
#define USB_DIAG_LEGACY_PLAT_SUBCMD_AT 1U

typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t src_chanid;
    uint32_t dst_chanid;
    uint32_t data_length;
    uint32_t data_crc32;
    uint32_t magic;
} usb_diag_legacy_msg_header_t;

typedef struct __attribute__((packed))
{
    uint32_t primary_cmd;
    uint32_t sub_cmd;
    uint32_t data_size;
} usb_diag_legacy_bll_header_t;

typedef struct __attribute__((packed))
{
    usb_diag_legacy_msg_header_t head;
    usb_diag_legacy_bll_header_t bll;
} usb_diag_legacy_packet_header_t;

typedef usb_diag_legacy_msg_header_t ComMsgHead_t;
typedef usb_diag_legacy_bll_header_t ComBllHead_t;
typedef usb_diag_legacy_packet_header_t ComPktHead_t;

#define A_OPEN USB_DIAG_LEGACY_A_OPEN
#define A_CLSE USB_DIAG_LEGACY_A_CLSE
#define A_WRTE USB_DIAG_LEGACY_A_WRTE

#define USB_DIAG_V1_MAGIC      0x47445742U /* "BWDG" little-endian */
#define USB_DIAG_V1_VERSION    1U
#define USB_DIAG_V1_HEADER_LEN 32U
/* Direct-DMA APLog pages use an aligned 64-byte V1 header region. */
#define USB_DIAG_V1_PAGE_HEADER_LEN 64U

#define USB_DIAG_NETBUF_SCHEMA_V1 1U
#define USB_DIAG_NETBUF_SCHEMA_V2 2U
#define USB_DIAG_NETBUF_SCHEMA_V3 3U
#define USB_DIAG_NETBUF_SCHEMA_V4 4U
#define USB_DIAG_NETBUF_SCHEMA_V5 5U
#define USB_DIAG_NETBUF_SCHEMA_V6 6U
#define USB_DIAG_SCHEMA_TEXT_V1 1U
#define USB_DIAG_SCHEMA_APLOG_RAW_TEXT_V1 USB_DIAG_SCHEMA_TEXT_V1
#define USB_DIAG_SCHEMA_APLOG_COUNTED_TEXT_V1 2U
/* Framed CLI text routed to the host cli window while cli_useusb=1. */
#define USB_DIAG_SCHEMA_CLI_TEXT_V1 3U
#define USB_DIAG_TASK_TIMING_SCHEMA_V1 1U
#define USB_DIAG_TASK_TIMING_SCHEMA_V2 2U
#define USB_DIAG_CRASH_CMD_SCHEMA_V1 1U
#define USB_DIAG_CRASH_META_SCHEMA_V1 2U
#define USB_DIAG_CRASH_CHUNK_SCHEMA_V1 3U
#define USB_DIAG_CRASH_DONE_SCHEMA_V1 4U
#define USB_DIAG_CRASH_STATUS_SCHEMA_V1 5U
#define USB_DIAG_CRASH_BLOCK_SCHEMA_V1 6U
#define USB_DIAG_CTRL_LOG_SRC_FILTER_SCHEMA_V1 2U
#define USB_DIAG_CTRL_APLOG_ATTACH_SCHEMA_V1 3U
#define USB_DIAG_CTRL_APLOG_FETCH_SCHEMA_V1 5U

typedef enum
{
    USB_DIAG_V1_TYPE_HELLO = 1U,
    USB_DIAG_V1_TYPE_FULL = 2U,
    USB_DIAG_V1_TYPE_DELTA = 3U,
    USB_DIAG_V1_TYPE_ACK = 4U,
    USB_DIAG_V1_TYPE_NACK = 5U,
    USB_DIAG_V1_TYPE_HEARTBEAT = 6U,
    USB_DIAG_V1_TYPE_CMD = 7U,
    USB_DIAG_V1_TYPE_EVENT = 8U
} usb_diag_v1_frame_type_t;

typedef enum
{
    USB_DIAG_V1_OBJ_CONTROL = 0U,
    USB_DIAG_V1_OBJ_NETBUF = 1U,
    USB_DIAG_V1_OBJ_VIRTIO = 2U,
    USB_DIAG_V1_OBJ_USB = 3U,
    USB_DIAG_V1_OBJ_TRACE = 4U,
    USB_DIAG_V1_OBJ_WIFI = 5U,
    USB_DIAG_V1_OBJ_TASK_TIMING = 6U,
    USB_DIAG_V1_OBJ_CRASH_DUMP = 7U,
    USB_DIAG_V1_OBJ_TEXT = 0x7FFFU
} usb_diag_v1_object_t;

typedef enum
{
    USB_DIAG_V1_FLAG_NONE = 0U,
    USB_DIAG_V1_FLAG_NEED_ACK = 1U << 0,
    USB_DIAG_V1_FLAG_RESPONSE = 1U << 1,
    USB_DIAG_V1_FLAG_ERROR = 1U << 2,
    USB_DIAG_V1_FLAG_APLOG_FETCH = 1U << 3
} usb_diag_v1_flags_t;

typedef enum
{
    USB_DIAG_NETBUF_TLV_RESOURCE_POOL_MAIN = 0x0001U,
    USB_DIAG_NETBUF_TLV_RESOURCE_POOL_FAST = 0x0002U,
    USB_DIAG_NETBUF_TLV_RESOURCE_POOL_NORMAL = 0x0003U,
    USB_DIAG_NETBUF_TLV_COPY_ENGINE_DEBUG = 0x0300U,
    USB_DIAG_NETBUF_TLV_PATH_VIRTIO_TX = 0x0310U,
    USB_DIAG_NETBUF_TLV_PATH_FAST_NAT = 0x0320U,
    USB_DIAG_NETBUF_TLV_PATH_USB_RX = 0x0330U,
    USB_DIAG_NETBUF_TLV_PATH_USB_TX = 0x0340U,
    USB_DIAG_NETBUF_TLV_PATH_BRIDGE_RX = 0x0350U,
    USB_DIAG_NETBUF_TLV_RESOURCE_CLASS_BASE = 0x0100U,
    USB_DIAG_NETBUF_TLV_RESOURCE_OWNER_BASE = 0x0200U,
    USB_DIAG_NETBUF_TLV_RESOURCE_CLASS_OWNER_BASE = 0x4000U
} usb_diag_netbuf_tlv_tag_t;

#define USB_DIAG_NETBUF_TLV_POOL_MAIN USB_DIAG_NETBUF_TLV_RESOURCE_POOL_MAIN
#define USB_DIAG_NETBUF_TLV_POOL_FAST USB_DIAG_NETBUF_TLV_RESOURCE_POOL_FAST
#define USB_DIAG_NETBUF_TLV_POOL_NORMAL USB_DIAG_NETBUF_TLV_RESOURCE_POOL_NORMAL
#define USB_DIAG_NETBUF_TLV_DEBUG USB_DIAG_NETBUF_TLV_COPY_ENGINE_DEBUG
#define USB_DIAG_NETBUF_TLV_VIRTIO_ZC USB_DIAG_NETBUF_TLV_PATH_VIRTIO_TX
#define USB_DIAG_NETBUF_TLV_FAST_NAT USB_DIAG_NETBUF_TLV_PATH_FAST_NAT
#define USB_DIAG_NETBUF_TLV_USB_RNDIS_ZC USB_DIAG_NETBUF_TLV_PATH_USB_RX
#define USB_DIAG_NETBUF_TLV_USB_RNDIS_TX_PATH USB_DIAG_NETBUF_TLV_PATH_USB_TX
#define USB_DIAG_NETBUF_TLV_BRIDGE_RX USB_DIAG_NETBUF_TLV_PATH_BRIDGE_RX
#define USB_DIAG_NETBUF_TLV_CLASS_BASE USB_DIAG_NETBUF_TLV_RESOURCE_CLASS_BASE
#define USB_DIAG_NETBUF_TLV_OWNER_BASE USB_DIAG_NETBUF_TLV_RESOURCE_OWNER_BASE
#define USB_DIAG_NETBUF_TLV_CLASS_OWNER_BASE USB_DIAG_NETBUF_TLV_RESOURCE_CLASS_OWNER_BASE

typedef enum
{
    USB_DIAG_TASK_TIMING_TLV_TOP8_SAMPLE = 0x0001U,
    USB_DIAG_TASK_TIMING_TLV_TOP8_BATCH = 0x0002U,
    USB_DIAG_TASK_TIMING_TLV_TASK_NAME = 0x0100U
} usb_diag_task_timing_tlv_tag_t;

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint8_t version;
    uint8_t type;
    uint16_t header_len;
    uint16_t flags;
    uint16_t object;
    uint16_t schema;
    uint16_t reserved;
    uint32_t session_id;
    uint32_t seq;
    uint32_t payload_len;
    uint32_t payload_crc32;
} usb_diag_v1_frame_header_t;

/* Occupies bytes [32, 64) of an APLog direct-DMA V1 frame. */
#define USB_DIAG_V1_PAGE_PROFILE_MAGIC 0x46525041U /* "APRF" little-endian */
#define USB_DIAG_V1_PAGE_PROFILE_VERSION 1U
typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint16_t version;
    uint16_t profile_len;
    uint32_t submit_ms;
    uint32_t submit_id;
    uint32_t completed_count;
    uint32_t previous_latency_ms;
    uint32_t previous_interval_ms;
    uint32_t reserved;
} usb_diag_v1_page_profile_t;

#define USB_DIAG_V2_VERSION    2U
#define USB_DIAG_V2_HEADER_LEN 12U

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint8_t  version;
    uint8_t  type;
    uint16_t object;
    uint16_t schema;
    uint16_t payload_len;
} usb_diag_v2_frame_header_t;

typedef struct __attribute__((packed))
{
    uint16_t tag;
    uint16_t len;
} usb_diag_v1_tlv_header_t;

#define USB_DIAG_APLOG_COUNTED_MAGIC 0x474F4C41U /* "ALOG" little-endian */
#define USB_DIAG_APLOG_COUNTED_VERSION_V1 1U
#define USB_DIAG_APLOG_COUNTED_VERSION_V2 2U

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint16_t version;
    uint16_t header_len;
    uint32_t text_len;
    uint32_t total_text_len_lo;
    uint32_t total_text_len_hi;
    uint32_t total_entry_count;
    uint32_t drop_entry_count;
} usb_diag_aplog_counted_text_v1_t;

/* V2 is a compact 12-byte record. Counters are low 16 bits and wrap. */
typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint8_t version;
    uint8_t header_len;
    uint16_t text_len;
    uint16_t total_entry_count;
    uint16_t drop_entry_count;
} usb_diag_aplog_counted_text_v2_t;

/*
 * Host attach fence for the APLog direct-DMA stream. The host first sends
 * PREPARE, which stops APLog draining while the existing page pool retains
 * new records. The firmware replies with ACK at a fresh BWDG session
 * boundary. Only COMMIT re-enables draining, so the first replayed APLog
 * page cannot start in the middle of a pre-open USB transfer.
 */
#define USB_DIAG_APLOG_ATTACH_CMD_PREPARE 1U
#define USB_DIAG_APLOG_ATTACH_CMD_COMMIT  2U
#define USB_DIAG_APLOG_ATTACH_CMD_ACK     3U

typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t nonce;
} usb_diag_aplog_attach_cmd_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t nonce;
    uint32_t session_id;
    uint32_t flags;
} usb_diag_aplog_attach_rsp_v1_t;

#define USB_DIAG_APLOG_FETCH_CMD_START 1U
#define USB_DIAG_APLOG_FETCH_RSP_DONE  2U

typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t request_id;
} usb_diag_aplog_fetch_cmd_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t request_id;
    uint32_t page_count;
    uint32_t payload_bytes;
    uint32_t drop_entries;
} usb_diag_aplog_fetch_rsp_v1_t;

typedef struct __attribute__((packed))
{
    uint16_t slot_size;
    uint16_t total;
    uint16_t used;
    uint16_t free_count;
    uint16_t low_watermark;
} usb_diag_netbuf_pool_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint16_t main_used;
    uint16_t main_peak;
    uint16_t fast_used;
    uint16_t fast_peak;
    uint16_t alloc_fail_delta;
    uint16_t main_reserve;
    uint16_t main_soft;
    uint16_t main_hard;
    uint16_t fast_reserve;
    uint16_t fast_soft;
    uint16_t fast_hard;
} usb_diag_netbuf_class_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint16_t main_used;
    uint16_t main_peak;
    uint16_t fast_used;
    uint16_t fast_peak;
} usb_diag_netbuf_owner_stats_v1_t;

typedef usb_diag_netbuf_owner_stats_v1_t usb_diag_netbuf_class_owner_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint16_t main_used;
    uint16_t main_peak;
    uint16_t normal_used;
    uint16_t normal_peak;
    uint16_t alloc_fail_delta;
    uint16_t main_reserve;
    uint16_t main_soft;
    uint16_t main_hard;
    uint16_t normal_reserve;
    uint16_t normal_soft;
    uint16_t normal_hard;
} usb_diag_netbuf_class_stats_v2_t;

typedef struct __attribute__((packed))
{
    uint16_t main_used;
    uint16_t main_peak;
    uint16_t normal_used;
    uint16_t normal_peak;
} usb_diag_netbuf_owner_stats_v2_t;

typedef usb_diag_netbuf_owner_stats_v2_t usb_diag_netbuf_class_owner_stats_v2_t;

typedef struct __attribute__((packed))
{
    uint32_t prefer_normal_requests;
    uint32_t prefer_normal_hits;
    uint32_t prefer_normal_fallback_main;
    uint32_t normal_spare_hits;
    uint32_t direct_main_hits;
    uint32_t normal_only_requests;
    uint32_t normal_only_hits;
    uint32_t normal_only_fail;
    uint32_t cache_clean_ops;
    uint32_t cache_clean_bytes;
    uint32_t cache_invalidate_ops;
    uint32_t cache_invalidate_bytes;
    uint32_t cache_clean_invalidate_ops;
    uint32_t cache_clean_invalidate_bytes;
    uint32_t memcpy_ops;
    uint32_t memcpy_bytes;
    uint32_t tx_fallback_copy_ops;
    uint32_t tx_fallback_copy_bytes;
    uint32_t rx_fallback_copy_ops;
    uint32_t rx_fallback_copy_bytes;
} usb_diag_netbuf_debug_stats_v2_t;

typedef struct __attribute__((packed))
{
    uint32_t tx_linkoutput_calls;
    uint32_t tx_direct_calls;
    uint32_t tx_direct_hits;
    uint32_t tx_direct_fail_unaligned;
    uint32_t tx_direct_fail_submit;
    uint32_t tx_reuse_attempts;
    uint32_t tx_reuse_hits;
    uint32_t tx_reuse_aligned_hits;
    uint32_t tx_reuse_misaligned_hits;
    uint32_t tx_reuse_fail_not_single;
    uint32_t tx_reuse_fail_not_uni;
    uint32_t tx_reuse_fail_data_mismatch;
    uint32_t tx_reuse_fail_len_mismatch;
    uint32_t tx_reuse_fail_not_device_visible;
    uint32_t tx_reuse_fail_rx_posted;
    uint32_t tx_reuse_fail_capacity;
} usb_diag_netbuf_virtio_zc_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t tx_linkoutput_calls;
    uint32_t tx_direct_calls;
    uint32_t tx_direct_hits;
    uint32_t tx_direct_fail_unaligned;
    uint32_t tx_direct_fail_submit;
    uint32_t tx_reuse_attempts;
    uint32_t tx_reuse_hits;
    uint32_t tx_reuse_aligned_hits;
    uint32_t tx_reuse_misaligned_hits;
    uint32_t tx_reuse_fail_not_single;
    uint32_t tx_reuse_fail_not_uni;
    uint32_t tx_reuse_fail_data_mismatch;
    uint32_t tx_reuse_fail_len_mismatch;
    uint32_t tx_reuse_fail_not_device_visible;
    uint32_t tx_reuse_fail_not_visible_main_pool;
    uint32_t tx_reuse_fail_not_visible_normal_pool;
    uint32_t tx_reuse_fail_not_visible_fast_forward;
    uint32_t tx_reuse_fail_not_visible_rx_posted;
    uint32_t tx_reuse_fail_not_visible_owner_usb;
    uint32_t tx_reuse_fail_not_visible_owner_lwip;
    uint32_t tx_reuse_fail_rx_posted;
    uint32_t tx_reuse_fail_capacity;
} usb_diag_netbuf_virtio_zc_stats_v2_t;

typedef struct __attribute__((packed))
{
    uint32_t tx_linkoutput_calls;
    uint32_t tx_direct_calls;
    uint32_t tx_direct_hits;
    uint32_t tx_direct_fail_unaligned;
    uint32_t tx_direct_fail_submit;
    uint32_t tx_direct_fail_no_desc;
    uint32_t tx_direct_fail_bad_head;
    uint32_t tx_direct_fail_add_chain;
    uint32_t tx_reuse_attempts;
    uint32_t tx_reuse_hits;
    uint32_t tx_reuse_aligned_hits;
    uint32_t tx_reuse_misaligned_hits;
    uint32_t tx_reuse_fail_not_single;
    uint32_t tx_reuse_fail_not_uni;
    uint32_t tx_reuse_fail_data_mismatch;
    uint32_t tx_reuse_fail_len_mismatch;
    uint32_t tx_reuse_fail_not_device_visible;
    uint32_t tx_reuse_fail_not_visible_main_pool;
    uint32_t tx_reuse_fail_not_visible_normal_pool;
    uint32_t tx_reuse_fail_not_visible_fast_forward;
    uint32_t tx_reuse_fail_not_visible_rx_posted;
    uint32_t tx_reuse_fail_not_visible_owner_usb;
    uint32_t tx_reuse_fail_not_visible_owner_lwip;
    uint32_t tx_reuse_fail_rx_posted;
    uint32_t tx_reuse_fail_capacity;
} usb_diag_netbuf_virtio_zc_stats_v3_t;

typedef struct __attribute__((packed))
{
    uint32_t rx_packets;
    uint32_t inbound_rx;
    uint32_t outbound_rx;
    uint32_t unknown_dir;
    uint32_t no_wan_netif;
    uint32_t no_lan_netif;
    uint32_t disabled;
    uint32_t short_frame;
    uint32_t non_ipv4;
    uint32_t fragmented;
    uint32_t unsupported_proto;
    uint32_t pure_ack;
    uint32_t tcp_control;
    uint32_t lookup_miss;
    uint32_t lookup_hit;
    uint32_t inbound_miss;
    uint32_t inbound_hit;
    uint32_t outbound_miss;
    uint32_t outbound_hit;
    uint32_t dry_run_hit;
    uint32_t forwarded;
    uint32_t fallback;
    uint32_t ttl_drop;
    uint32_t mac_miss;
    uint32_t alloc_fail;
    uint32_t checksum_fail;
    uint32_t tx_fail;
} usb_diag_netbuf_fast_nat_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t rx_submit_pkts;
    uint32_t rx_submit_bytes;
    uint32_t rx_zerocopy_hits;
    uint32_t rx_zerocopy_lwip_inline_hits;
    uint32_t rx_zerocopy_lwip_borrowed_hits;
    uint32_t rx_zerocopy_fallbacks;
    uint32_t rx_zerocopy_pressure_fallbacks;
    uint32_t rx_zerocopy_lwip_forced_fallbacks;
    uint32_t rx_zerocopy_lwip_budget_fallbacks;
    uint32_t rx_zerocopy_bridge_eth_forward_hits;
    uint32_t rx_zerocopy_bridge_local_control_hits;
    uint32_t rx_zerocopy_release_count;
    uint32_t rx_zerocopy_short_drop;
    uint32_t rx_zerocopy_proto_drop;
    uint32_t rx_zerocopy_alloc_fail;
} usb_diag_netbuf_usb_rndis_zc_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t fallback_copy_attempts;
    uint32_t wan_try_main_visible;
    uint32_t wan_try_main_visible_hit;
    uint32_t wan_try_main_visible_fail;
    uint32_t skip_l2_multicast;
    uint32_t skip_non_ipv4;
    uint32_t skip_bad_ipv4;
    uint32_t skip_ip_multicast_or_broadcast;
    uint32_t skip_bridge_unknown;
    uint32_t skip_lan_ip;
    uint32_t skip_lan_subnet;
} usb_diag_netbuf_usb_rndis_tx_path_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t input_total;
    uint32_t usb_input_total;
    uint32_t usb_group_total;
    uint32_t usb_group_to_cpu;
    uint32_t usb_group_forward_only;
    uint32_t usb_local_mac_to_cpu;
    uint32_t usb_unicast_forward_only;
} usb_diag_netbuf_bridge_rx_stats_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t input_total;
    uint32_t usb_input_total;
    uint32_t usb_group_total;
    uint32_t usb_group_to_cpu;
    uint32_t usb_group_forward_only;
    uint32_t usb_local_mac_to_cpu;
    uint32_t usb_bridge_mac_to_cpu;
    uint32_t usb_port_mac_to_cpu;
    uint32_t usb_unicast_forward_only;
} usb_diag_netbuf_bridge_rx_stats_v2_t;

#define USB_DIAG_TASK_TIMING_TOP_COUNT 8U
#define USB_DIAG_TASK_TIMING_BATCH_COUNT 10U
#define USB_DIAG_TASK_TIMING_TOP_COUNT_V2 6U
#define USB_DIAG_TASK_TIMING_BATCH_COUNT_V2 10U

typedef struct __attribute__((packed))
{
    uint32_t task_handle;
    uint32_t runtime_delta;
    uint16_t cpu_permille;
    uint16_t stack_hwm;
    uint8_t priority;
    uint8_t state;
    uint16_t reserved;
    char name[16];
} usb_diag_task_timing_top_entry_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    uint32_t runtime_total_delta;
    uint16_t sample_period_ms;
    uint8_t top_count;
    uint8_t total_task_count;
    uint8_t truncated;
    uint8_t active_sessions;
    uint16_t reserved;
    usb_diag_task_timing_top_entry_v1_t top[USB_DIAG_TASK_TIMING_TOP_COUNT];
} usb_diag_task_timing_top8_sample_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t batch_seq;
    uint16_t sample_period_ms;
    uint8_t sample_count;
    uint8_t reserved;
    usb_diag_task_timing_top8_sample_v1_t samples[USB_DIAG_TASK_TIMING_BATCH_COUNT];
} usb_diag_task_timing_top8_batch_v1_t;

typedef struct __attribute__((packed))
{
    uint16_t task_id;
    uint16_t cpu_permille;
    uint16_t stack_hwm;
    uint8_t priority;
    uint8_t state;
    uint32_t runtime_delta;
} usb_diag_task_timing_top_entry_v2_t;

typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    uint32_t runtime_total_delta;
    uint16_t sample_period_ms;
    uint8_t top_count;
    uint8_t total_task_count;
    uint8_t truncated;
    uint8_t active_sessions;
    uint16_t reserved;
    usb_diag_task_timing_top_entry_v2_t top[USB_DIAG_TASK_TIMING_TOP_COUNT_V2];
} usb_diag_task_timing_top_sample_v2_t;

typedef struct __attribute__((packed))
{
    uint32_t batch_seq;
    uint16_t sample_period_ms;
    uint8_t sample_count;
    uint8_t reserved;
    usb_diag_task_timing_top_sample_v2_t samples[USB_DIAG_TASK_TIMING_BATCH_COUNT_V2];
} usb_diag_task_timing_top_batch_v2_t;

typedef struct __attribute__((packed))
{
    uint16_t task_id;
    uint8_t name_len;
    uint8_t reserved;
} usb_diag_task_timing_task_name_v2_t;

typedef enum
{
    USB_DIAG_CRASH_CMD_REDUMP = 1U,
    USB_DIAG_CRASH_CMD_STATUS = 2U,
    USB_DIAG_CRASH_CMD_SET_FLOW_CONTROL = 3U,
    USB_DIAG_CRASH_CMD_BLOCK_ACK = 4U,
    USB_DIAG_CRASH_CMD_BLOCK_NACK = 5U
} usb_diag_crash_cmd_id_t;

#define USB_DIAG_CRASH_FLOW_CONTROL_BLOCK_ACK 1U

typedef enum
{
    USB_DIAG_CRASH_STATUS_IDLE = 0U,
    USB_DIAG_CRASH_STATUS_WAIT_LINK = 1U,
    USB_DIAG_CRASH_STATUS_ACTIVE = 2U,
    USB_DIAG_CRASH_STATUS_DONE = 3U
} usb_diag_crash_dump_state_t;

typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t arg2;
} usb_diag_crash_cmd_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t dump_id;
    uint32_t crash_kind;
    uint32_t region_count;
    uint32_t region_index;
    uint32_t region_addr;
    uint32_t region_len;
    uint32_t chunk_size;
    uint32_t name_len;
} usb_diag_crash_meta_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t dump_id;
    uint32_t region_index;
    uint32_t offset;
    uint16_t data_len;
    uint16_t flags;
    uint32_t running_crc32;
} usb_diag_crash_chunk_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t dump_id;
    uint32_t region_index;
    uint32_t region_len;
    uint32_t region_crc32;
    uint32_t total_bytes;
    uint32_t sent_bytes;
} usb_diag_crash_done_v1_t;

typedef struct __attribute__((packed))
{
    uint32_t dump_id;
    uint32_t crash_kind;
    uint32_t region_count;
    uint32_t dump_state;
    uint32_t total_bytes;
    uint32_t sent_bytes;
    uint32_t active_region_index;
    uint32_t active_region_offset;
} usb_diag_crash_status_v1_t;

/* Sent after a crash-dump block. The host verifies the block CRC and replies
 * with BLOCK_ACK or BLOCK_NACK before the target sends the next block. */
typedef struct __attribute__((packed))
{
    uint32_t dump_id;
    uint32_t region_index;
    uint32_t block_offset;
    uint32_t block_len;
    uint32_t block_crc32;
} usb_diag_crash_block_v1_t;

/* The missing_chunk_mask bit i maps to the i-th chunk in the announced
 * block. A zero mask is used with BLOCK_ACK. */
typedef struct __attribute__((packed))
{
    uint32_t command;
    uint32_t dump_id;
    uint32_t region_index;
    uint32_t block_offset;
    uint32_t missing_chunk_mask;
} usb_diag_crash_block_ack_v1_t;

uint32_t usb_diag_crc32(const void *data, size_t len, uint32_t seed);
void usb_diag_v1_fill_header(usb_diag_v1_frame_header_t *header,
                             uint8_t type,
                             uint16_t object,
                             uint16_t schema,
                             uint16_t flags,
                             uint32_t session_id,
                             uint32_t seq,
                             uint32_t payload_len,
                             uint32_t payload_crc32);
int usb_diag_v1_validate_header(const usb_diag_v1_frame_header_t *header,
                                uint32_t max_payload_len);

/* V2: minimal 12-byte header, no CRC / session / seq / flags. */
void usb_diag_v2_fill_header(usb_diag_v2_frame_header_t *header,
                             uint8_t type,
                             uint16_t object,
                             uint16_t schema,
                             uint16_t payload_len);

#endif /* U560_USB_DIAG_PROTOCOL_H */
