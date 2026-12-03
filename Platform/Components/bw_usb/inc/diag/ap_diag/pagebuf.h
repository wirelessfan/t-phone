/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : pagebuf.h
Description : Page buffering for AP diagnostic data.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_PAGEBUF_H
#define U560_AP_DIAG_PAGEBUF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP_DIAG_PAGE_SIZE_DEFAULT   2048U
#define AP_DIAG_PAGE_COUNT_DEFAULT  2U
#define AP_DIAG_PAGEBUF_MAX_PAGES   8U
#define AP_DIAG_PAGEBUF_FLAG_OVERWRITE_OLDEST 0x00000001U
/* Keep sent pages for Fetch; allocation replaces the oldest sent page first. */
#define AP_DIAG_PAGEBUF_FLAG_RETAIN_HISTORY    0x00000002U
#define AP_DIAG_PAGEBUF_SNAPSHOT_PREFIX_MAX 64U

typedef enum
{
    AP_DIAG_DOMAIN_MSG = 1U,
    AP_DIAG_DOMAIN_LOG = 2U,
    AP_DIAG_DOMAIN_WIFI_SDIO = 3U,
    AP_DIAG_DOMAIN_PS = 4U,
    AP_DIAG_DOMAIN_GNSS = 5U,
    AP_DIAG_DOMAIN_BULK = 6U
} ap_diag_domain_t;

typedef enum
{
    AP_DIAG_PAGE_STATE_FREE = 0U,
    AP_DIAG_PAGE_STATE_FILLING = 1U,
    AP_DIAG_PAGE_STATE_SEALED = 2U,
    AP_DIAG_PAGE_STATE_SENDING = 3U
} ap_diag_page_state_t;

typedef struct __attribute__((packed))
{
    uint16_t domain;
    uint16_t schema;
    uint16_t object;
    uint16_t frame_flags;
    uint16_t frame_type;
    uint16_t frame_version;
    uint16_t transport_flags;
    uint32_t session_id;
    uint32_t frame_seq;
    uint32_t seq;
    uint32_t timestamp_ms;
    uint32_t used_len;
    uint32_t payload_crc32;
    uint16_t state_flags;
    uint16_t reserved;
} ap_diag_page_view_t;

typedef void (*ap_diag_pagebuf_drop_callback_t)(const ap_diag_page_view_t *view,
                                                const uint8_t *payload,
                                                uint32_t payload_len,
                                                void *arg);

typedef struct
{
    ap_diag_domain_t domain;
    uint16_t schema;
    uint16_t object;
    uint16_t frame_flags;
    uint16_t frame_type;
    uint16_t frame_version;
    uint16_t transport_flags;
    uint32_t session_id;
    uint32_t frame_seq;
} ap_diag_page_meta_t;

typedef struct
{
    ap_diag_page_view_t view;
    ap_diag_page_state_t state;
    uint32_t used_len;
    /* A transient DTR open may drain bytes before the tool starts reading. */
    uint32_t sent_len;
    uint32_t attached_sent_len;
    uint32_t reserved_len;
    uint32_t consumer_mask;
    uint32_t consumed_mask;
} ap_diag_page_slot_t;

typedef struct
{
    uint8_t *storage;
    uint32_t storage_size;
    /* Physical DMA page stride; payload begins after payload_offset bytes. */
    uint16_t page_size;
    uint16_t payload_offset;
    uint16_t page_count;
    uint32_t flags;
    ap_diag_page_meta_t default_meta;
    ap_diag_pagebuf_drop_callback_t drop_callback;
    void *drop_callback_arg;
} ap_diag_pagebuf_cfg_t;

typedef struct ap_diag_pagebuf
{
    ap_diag_pagebuf_cfg_t cfg;
    ap_diag_page_slot_t pages[AP_DIAG_PAGEBUF_MAX_PAGES];
    uint32_t page_count;
    uint32_t fill_page;
    uint32_t ready_queue[AP_DIAG_PAGEBUF_MAX_PAGES];
    uint32_t ready_head;
    uint32_t ready_tail;
    uint32_t ready_count;
    uint32_t seq;
    uint32_t reservation_len;
    uint8_t *reservation_ptr;
    uint32_t consumer_mask;
} ap_diag_pagebuf_t;

typedef struct
{
    ap_diag_page_view_t view;
    ap_diag_page_state_t state;
    uintptr_t page_addr;
    uintptr_t payload_addr;
    uint32_t used_len;
    uint32_t sent_len;
    uint32_t reserved_len;
    uint32_t consumer_mask;
    uint32_t consumed_mask;
    uint32_t prefix_len;
    uint8_t prefix[AP_DIAG_PAGEBUF_SNAPSHOT_PREFIX_MAX];
} ap_diag_page_snapshot_t;

int ap_diag_pagebuf_init(ap_diag_pagebuf_t *pagebuf, const ap_diag_pagebuf_cfg_t *cfg);
void ap_diag_pagebuf_deinit(ap_diag_pagebuf_t *pagebuf);
void ap_diag_pagebuf_set_drop_callback(ap_diag_pagebuf_t *pagebuf,
                                       ap_diag_pagebuf_drop_callback_t callback,
                                       void *arg);

uint8_t *ap_diag_pagebuf_reserve(ap_diag_pagebuf_t *pagebuf, uint32_t len);
uint8_t *ap_diag_pagebuf_reserve_ex(ap_diag_pagebuf_t *pagebuf,
                                    const ap_diag_page_meta_t *meta,
                                    uint32_t len);
int ap_diag_pagebuf_commit(ap_diag_pagebuf_t *pagebuf, uint32_t len);
int ap_diag_pagebuf_seal(ap_diag_pagebuf_t *pagebuf);

int ap_diag_pagebuf_peek_ready(const ap_diag_pagebuf_t *pagebuf,
                               const ap_diag_page_view_t **view,
                               const uint8_t **payload,
                               uint32_t *payload_len);
void ap_diag_pagebuf_pop_ready(ap_diag_pagebuf_t *pagebuf);
void ap_diag_pagebuf_set_consumer_mask(ap_diag_pagebuf_t *pagebuf, uint32_t consumer_mask);
uint32_t ap_diag_pagebuf_get_consumer_mask(const ap_diag_pagebuf_t *pagebuf);
int ap_diag_pagebuf_peek_ready_for(const ap_diag_pagebuf_t *pagebuf,
                                   uint32_t consumer_mask,
                                   const ap_diag_page_view_t **view,
                                   const uint8_t **payload,
                                   uint32_t *payload_len);
int ap_diag_pagebuf_peek_ready_after_seq(const ap_diag_pagebuf_t *pagebuf,
                                         uint32_t after_seq,
                                         const ap_diag_page_view_t **view,
                                         const uint8_t **payload,
                                         uint32_t *payload_len);
/* Returns the oldest unsent range, including the current filling page. */
int ap_diag_pagebuf_peek_unsent(const ap_diag_pagebuf_t *pagebuf,
                                uint32_t attached,
                                const ap_diag_page_view_t **view,
                                const uint8_t **payload,
                                uint32_t *payload_len,
                                uint32_t *sent_end);
int ap_diag_pagebuf_mark_sent(ap_diag_pagebuf_t *pagebuf,
                              uint32_t attached,
                              uint32_t page_seq,
                              uint32_t sent_end);
uint32_t ap_diag_pagebuf_has_unsent(const ap_diag_pagebuf_t *pagebuf, uint32_t attached);
void ap_diag_pagebuf_consume_for(ap_diag_pagebuf_t *pagebuf, uint32_t consumer_mask);

uint32_t ap_diag_pagebuf_ready_count(const ap_diag_pagebuf_t *pagebuf);
uint32_t ap_diag_pagebuf_current_used(const ap_diag_pagebuf_t *pagebuf);
uint32_t ap_diag_pagebuf_current_age_ms(const ap_diag_pagebuf_t *pagebuf);
uint32_t ap_diag_pagebuf_free_space(const ap_diag_pagebuf_t *pagebuf);
uint32_t ap_diag_pagebuf_payload_capacity(const ap_diag_pagebuf_t *pagebuf);
uint32_t ap_diag_pagebuf_page_count(const ap_diag_pagebuf_t *pagebuf);
int ap_diag_pagebuf_snapshot_page(const ap_diag_pagebuf_t *pagebuf,
                                  uint32_t page_index,
                                  uint32_t prefix_len,
                                  ap_diag_page_snapshot_t *snapshot);
uint8_t *ap_diag_pagebuf_payload_prepend(const ap_diag_pagebuf_t *pagebuf,
                                         const uint8_t *payload,
                                         uint32_t prefix_len);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_PAGEBUF_H */
