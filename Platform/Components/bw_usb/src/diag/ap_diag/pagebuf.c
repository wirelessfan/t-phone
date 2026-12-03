/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : pagebuf.c
Description : Page buffering for AP diagnostic data.
History:
***************************************************************************/

#include "ap_diag/pagebuf.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

extern volatile uint32_t ulPortInterruptNesting;

static uint32_t ap_diag_pagebuf_now_ms(void)
{
    TickType_t ticks;

    ticks = (ulPortInterruptNesting != 0UL)
        ? xTaskGetTickCountFromISR()
        : xTaskGetTickCount();
    return (uint32_t)(ticks * portTICK_PERIOD_MS);
}

static ap_diag_page_meta_t ap_diag_pagebuf_meta_or_default(const ap_diag_pagebuf_t *pagebuf,
                                                           const ap_diag_page_meta_t *meta)
{
    if ((pagebuf != NULL) && (meta != NULL))
    {
        return *meta;
    }

    if (pagebuf != NULL)
    {
        return pagebuf->cfg.default_meta;
    }

    return (ap_diag_page_meta_t){0};
}

static uint32_t ap_diag_pagebuf_payload_capacity_internal(const ap_diag_pagebuf_t *pagebuf)
{
    return (uint32_t)pagebuf->cfg.page_size - (uint32_t)pagebuf->cfg.payload_offset;
}

static uint8_t *ap_diag_pagebuf_page_payload(const ap_diag_pagebuf_t *pagebuf, uint32_t page_index)
{
    return pagebuf->cfg.storage + (page_index * pagebuf->cfg.page_size) + pagebuf->cfg.payload_offset;
}

static uint32_t ap_diag_pagebuf_find_free_page(const ap_diag_pagebuf_t *pagebuf)
{
    uint32_t i;

    for (i = 0U; i < pagebuf->page_count; i++)
    {
        if (pagebuf->pages[i].state == AP_DIAG_PAGE_STATE_FREE)
        {
            return i;
        }
    }

    return pagebuf->page_count;
}

static int ap_diag_pagebuf_overwrite_enabled(const ap_diag_pagebuf_t *pagebuf)
{
    return ((pagebuf != NULL) &&
            ((pagebuf->cfg.flags & AP_DIAG_PAGEBUF_FLAG_OVERWRITE_OLDEST) != 0U))
        ? 1
        : 0;
}

static int ap_diag_pagebuf_push_ready(ap_diag_pagebuf_t *pagebuf, uint32_t page_index)
{
    uint32_t next_head;

    if (pagebuf->ready_count >= pagebuf->page_count)
    {
        return -1;
    }

    next_head = (pagebuf->ready_head + 1U) % pagebuf->page_count;
    pagebuf->ready_queue[pagebuf->ready_head] = page_index;
    pagebuf->ready_head = next_head;
    pagebuf->ready_count++;
    return 0;
}

static uint32_t ap_diag_pagebuf_ready_pos_to_index(const ap_diag_pagebuf_t *pagebuf, uint32_t ready_pos)
{
    return pagebuf->ready_queue[(pagebuf->ready_tail + ready_pos) % pagebuf->page_count];
}

static uint32_t ap_diag_pagebuf_remove_ready_at(ap_diag_pagebuf_t *pagebuf, uint32_t ready_pos)
{
    uint32_t page_index;
    uint32_t i;

    page_index = ap_diag_pagebuf_ready_pos_to_index(pagebuf, ready_pos);
    for (i = ready_pos; (i + 1U) < pagebuf->ready_count; i++)
    {
        uint32_t dst = (pagebuf->ready_tail + i) % pagebuf->page_count;
        uint32_t src = (pagebuf->ready_tail + i + 1U) % pagebuf->page_count;
        pagebuf->ready_queue[dst] = pagebuf->ready_queue[src];
    }

    if (pagebuf->ready_count != 0U)
    {
        pagebuf->ready_count--;
    }
    pagebuf->ready_head = (pagebuf->ready_tail + pagebuf->ready_count) % pagebuf->page_count;
    return page_index;
}

static void ap_diag_pagebuf_reset_slot(ap_diag_page_slot_t *slot)
{
    if (slot == NULL)
    {
        return;
    }

    memset(&slot->view, 0, sizeof(slot->view));
    slot->state = AP_DIAG_PAGE_STATE_FREE;
    slot->used_len = 0U;
    slot->sent_len = 0U;
    slot->attached_sent_len = 0U;
    slot->reserved_len = 0U;
    slot->consumer_mask = 0U;
    slot->consumed_mask = 0U;
}

static void ap_diag_pagebuf_note_drop(ap_diag_pagebuf_t *pagebuf, const ap_diag_page_slot_t *slot)
{
    ap_diag_pagebuf_drop_callback_t callback;

    if ((pagebuf == NULL) || (slot == NULL) || (slot->used_len == 0U))
    {
        return;
    }

    callback = pagebuf->cfg.drop_callback;
    if (callback == NULL)
    {
        return;
    }

    callback(&slot->view,
             ap_diag_pagebuf_page_payload(pagebuf, (uint32_t)(slot - &pagebuf->pages[0])),
             slot->used_len,
             pagebuf->cfg.drop_callback_arg);
}

static int ap_diag_pagebuf_drop_oldest_ready(ap_diag_pagebuf_t *pagebuf)
{
    uint32_t page_index;
    uint32_t ready_pos;

    if ((pagebuf == NULL) || (pagebuf->ready_count == 0U))
    {
        return -1;
    }

    for (ready_pos = 0U; ready_pos < pagebuf->ready_count; ready_pos++)
    {
        uint32_t candidate = ap_diag_pagebuf_ready_pos_to_index(pagebuf, ready_pos);
        const ap_diag_page_slot_t *slot = &pagebuf->pages[candidate];

        if (((pagebuf->cfg.flags & AP_DIAG_PAGEBUF_FLAG_RETAIN_HISTORY) == 0U) ||
            ((slot->consumed_mask & slot->consumer_mask) == slot->consumer_mask))
        {
            break;
        }
    }

    if (ready_pos >= pagebuf->ready_count)
    {
        return -1;
    }

    page_index = ap_diag_pagebuf_remove_ready_at(pagebuf, ready_pos);
    if (page_index >= pagebuf->page_count)
    {
        return -2;
    }

    if ((pagebuf->cfg.flags & AP_DIAG_PAGEBUF_FLAG_RETAIN_HISTORY) == 0U)
    {
        ap_diag_pagebuf_note_drop(pagebuf, &pagebuf->pages[page_index]);
    }
    ap_diag_pagebuf_reset_slot(&pagebuf->pages[page_index]);
    return 0;
}

static uint32_t ap_diag_pagebuf_alloc_free_page(ap_diag_pagebuf_t *pagebuf)
{
    uint32_t page_index;

    if (pagebuf == NULL)
    {
        return UINT32_MAX;
    }

    page_index = ap_diag_pagebuf_find_free_page(pagebuf);
    if ((page_index >= pagebuf->page_count) &&
        (ap_diag_pagebuf_overwrite_enabled(pagebuf) != 0) &&
        (ap_diag_pagebuf_drop_oldest_ready(pagebuf) == 0))
    {
        page_index = ap_diag_pagebuf_find_free_page(pagebuf);
    }

    return page_index;
}

static void ap_diag_pagebuf_apply_meta(ap_diag_page_slot_t *slot, const ap_diag_page_meta_t *meta)
{
    if ((slot == NULL) || (meta == NULL))
    {
        return;
    }

    slot->view.domain = (uint16_t)meta->domain;
    slot->view.schema = meta->schema;
    slot->view.object = meta->object;
    slot->view.frame_flags = meta->frame_flags;
    slot->view.frame_type = meta->frame_type;
    slot->view.frame_version = meta->frame_version;
    slot->view.transport_flags = meta->transport_flags;
    slot->view.session_id = meta->session_id;
    slot->view.frame_seq = meta->frame_seq;
}

static int ap_diag_pagebuf_meta_matches(const ap_diag_page_slot_t *slot, const ap_diag_page_meta_t *meta)
{
    if ((slot == NULL) || (meta == NULL))
    {
        return 0;
    }

    return (slot->view.domain == (uint16_t)meta->domain) &&
           (slot->view.schema == meta->schema) &&
           (slot->view.object == meta->object) &&
           (slot->view.frame_flags == meta->frame_flags) &&
           (slot->view.frame_type == meta->frame_type) &&
           (slot->view.frame_version == meta->frame_version) &&
           (slot->view.transport_flags == meta->transport_flags) &&
           (slot->view.session_id == meta->session_id) &&
           (slot->view.frame_seq == meta->frame_seq);
}

int ap_diag_pagebuf_init(ap_diag_pagebuf_t *pagebuf, const ap_diag_pagebuf_cfg_t *cfg)
{
    uint32_t i;
    uint32_t storage_pages;

    if ((pagebuf == NULL) || (cfg == NULL) || (cfg->storage == NULL) ||
        (cfg->page_size == 0U) || (cfg->payload_offset >= cfg->page_size) ||
        (cfg->page_count == 0U))
    {
        return -1;
    }

    if (cfg->page_count > AP_DIAG_PAGEBUF_MAX_PAGES)
    {
        return -2;
    }

    storage_pages = cfg->storage_size / cfg->page_size;
    if (storage_pages < cfg->page_count)
    {
        return -3;
    }

    memset(pagebuf, 0, sizeof(*pagebuf));
    pagebuf->cfg = *cfg;
    pagebuf->page_count = cfg->page_count;
    pagebuf->fill_page = pagebuf->page_count;
    pagebuf->seq = 1U;
    pagebuf->consumer_mask = 1U;

    for (i = 0U; i < pagebuf->page_count; i++)
    {
        ap_diag_pagebuf_reset_slot(&pagebuf->pages[i]);
    }

    return 0;
}

void ap_diag_pagebuf_deinit(ap_diag_pagebuf_t *pagebuf)
{
    if (pagebuf == NULL)
    {
        return;
    }

    memset(pagebuf, 0, sizeof(*pagebuf));
}

void ap_diag_pagebuf_set_drop_callback(ap_diag_pagebuf_t *pagebuf,
                                       ap_diag_pagebuf_drop_callback_t callback,
                                       void *arg)
{
    if (pagebuf == NULL)
    {
        return;
    }

    pagebuf->cfg.drop_callback = callback;
    pagebuf->cfg.drop_callback_arg = arg;
}

static int ap_diag_pagebuf_open_new_fill_page(ap_diag_pagebuf_t *pagebuf, const ap_diag_page_meta_t *meta)
{
    uint32_t page_index;
    ap_diag_page_slot_t *slot;
    ap_diag_page_meta_t use_meta;

    page_index = ap_diag_pagebuf_alloc_free_page(pagebuf);
    if (page_index >= pagebuf->page_count)
    {
        return -1;
    }

    slot = &pagebuf->pages[page_index];
    slot->state = AP_DIAG_PAGE_STATE_FILLING;
    use_meta = ap_diag_pagebuf_meta_or_default(pagebuf, meta);
    ap_diag_pagebuf_apply_meta(slot, &use_meta);
    slot->view.seq = pagebuf->seq++;
    slot->view.timestamp_ms = ap_diag_pagebuf_now_ms();
    slot->view.used_len = 0U;
    slot->view.payload_crc32 = 0U;
    slot->view.state_flags = 0U;
    slot->view.reserved = 0U;
    slot->used_len = 0U;
    slot->sent_len = 0U;
    slot->attached_sent_len = 0U;
    slot->reserved_len = 0U;
    slot->consumer_mask = pagebuf->consumer_mask;
    slot->consumed_mask = 0U;
    pagebuf->fill_page = page_index;
    return 0;
}

static int ap_diag_pagebuf_seal_fill_page(ap_diag_pagebuf_t *pagebuf)
{
    ap_diag_page_slot_t *slot;
    uint32_t page_index;

    if (pagebuf->fill_page >= pagebuf->page_count)
    {
        return 0;
    }

    page_index = pagebuf->fill_page;
    slot = &pagebuf->pages[page_index];
    if (slot->state != AP_DIAG_PAGE_STATE_FILLING)
    {
        pagebuf->fill_page = pagebuf->page_count;
        return 0;
    }

    if (slot->used_len == 0U)
    {
        ap_diag_pagebuf_reset_slot(slot);
        pagebuf->fill_page = pagebuf->page_count;
        return 0;
    }

    if (slot->consumer_mask == 0U)
    {
        ap_diag_pagebuf_reset_slot(slot);
        pagebuf->fill_page = pagebuf->page_count;
        return 0;
    }

    slot->view.used_len = slot->used_len;
    slot->view.payload_crc32 = 0U;
    slot->view.state_flags = 0x0001U;
    slot->state = AP_DIAG_PAGE_STATE_SEALED;
    /* A filling page can have been sent incrementally before it is sealed. */
    if (slot->sent_len == slot->used_len)
    {
        slot->consumed_mask |= slot->consumer_mask;
    }
    pagebuf->fill_page = pagebuf->page_count;
    if (ap_diag_pagebuf_push_ready(pagebuf, page_index) != 0)
    {
        return -1;
    }

    return 0;
}

uint8_t *ap_diag_pagebuf_reserve_ex(ap_diag_pagebuf_t *pagebuf,
                                    const ap_diag_page_meta_t *meta,
                                    uint32_t len)
{
    ap_diag_page_slot_t *slot;
    uint32_t page_index;
    uint32_t free_bytes;
    ap_diag_page_meta_t use_meta;

    if ((pagebuf == NULL) || (len == 0U) ||
        (len > ap_diag_pagebuf_payload_capacity_internal(pagebuf)))
    {
        return NULL;
    }

    if (pagebuf->reservation_ptr != NULL)
    {
        return NULL;
    }

    use_meta = ap_diag_pagebuf_meta_or_default(pagebuf, meta);

    if (pagebuf->fill_page >= pagebuf->page_count)
    {
        if (ap_diag_pagebuf_open_new_fill_page(pagebuf, &use_meta) != 0)
        {
            return NULL;
        }
    }

    page_index = pagebuf->fill_page;
    slot = &pagebuf->pages[page_index];
    if (slot->state != AP_DIAG_PAGE_STATE_FILLING)
    {
        return NULL;
    }

    if (ap_diag_pagebuf_meta_matches(slot, &use_meta) == 0)
    {
        if (slot->used_len != 0U)
        {
            if (ap_diag_pagebuf_seal_fill_page(pagebuf) != 0)
            {
                return NULL;
            }
            if (ap_diag_pagebuf_open_new_fill_page(pagebuf, &use_meta) != 0)
            {
                return NULL;
            }
            page_index = pagebuf->fill_page;
            slot = &pagebuf->pages[page_index];
        }
        else
        {
            ap_diag_pagebuf_apply_meta(slot, &use_meta);
        }
    }

    if (slot->consumer_mask != pagebuf->consumer_mask)
    {
        if (slot->used_len != 0U)
        {
            if (ap_diag_pagebuf_seal_fill_page(pagebuf) != 0)
            {
                return NULL;
            }
            if (ap_diag_pagebuf_open_new_fill_page(pagebuf, &use_meta) != 0)
            {
                return NULL;
            }
            page_index = pagebuf->fill_page;
            slot = &pagebuf->pages[page_index];
        }
        else
        {
            slot->consumer_mask = pagebuf->consumer_mask;
            slot->consumed_mask = 0U;
        }
    }

    free_bytes = ap_diag_pagebuf_payload_capacity_internal(pagebuf) - slot->used_len;
    if (len > free_bytes)
    {
        if (ap_diag_pagebuf_seal_fill_page(pagebuf) != 0)
        {
            return NULL;
        }
        if (ap_diag_pagebuf_open_new_fill_page(pagebuf, &use_meta) != 0)
        {
            return NULL;
        }
        page_index = pagebuf->fill_page;
        slot = &pagebuf->pages[page_index];
        free_bytes = ap_diag_pagebuf_payload_capacity_internal(pagebuf) - slot->used_len;
        if (len > free_bytes)
        {
            return NULL;
        }
    }

    pagebuf->reservation_ptr = ap_diag_pagebuf_page_payload(pagebuf, page_index) + slot->used_len;
    pagebuf->reservation_len = len;
    slot->reserved_len = len;
    return pagebuf->reservation_ptr;
}

uint8_t *ap_diag_pagebuf_reserve(ap_diag_pagebuf_t *pagebuf, uint32_t len)
{
    return ap_diag_pagebuf_reserve_ex(pagebuf, NULL, len);
}

int ap_diag_pagebuf_commit(ap_diag_pagebuf_t *pagebuf, uint32_t len)
{
    ap_diag_page_slot_t *slot;

    if ((pagebuf == NULL) || (pagebuf->reservation_ptr == NULL))
    {
        return -1;
    }

    if (len > pagebuf->reservation_len)
    {
        return -2;
    }

    if (pagebuf->fill_page >= pagebuf->page_count)
    {
        return -3;
    }

    slot = &pagebuf->pages[pagebuf->fill_page];
    if ((slot->state != AP_DIAG_PAGE_STATE_FILLING) || (slot->reserved_len < len))
    {
        return -4;
    }

    slot->used_len += len;
    slot->reserved_len = 0U;
    pagebuf->reservation_len = 0U;
    pagebuf->reservation_ptr = NULL;

    if (slot->used_len > ap_diag_pagebuf_payload_capacity_internal(pagebuf))
    {
        return -5;
    }

    if (slot->used_len == ap_diag_pagebuf_payload_capacity_internal(pagebuf))
    {
        return ap_diag_pagebuf_seal(pagebuf);
    }

    return 0;
}

int ap_diag_pagebuf_seal(ap_diag_pagebuf_t *pagebuf)
{
    if (pagebuf == NULL)
    {
        return -1;
    }

    if (pagebuf->reservation_ptr != NULL)
    {
        return -2;
    }

    return ap_diag_pagebuf_seal_fill_page(pagebuf);
}

int ap_diag_pagebuf_peek_ready(const ap_diag_pagebuf_t *pagebuf,
                               const ap_diag_page_view_t **view,
                               const uint8_t **payload,
                               uint32_t *payload_len)
{
    if ((pagebuf == NULL) || (view == NULL) || (payload == NULL) || (payload_len == NULL))
    {
        return -1;
    }

    if (pagebuf->ready_count == 0U)
    {
        *view = NULL;
        *payload = NULL;
        *payload_len = 0U;
        return 0;
    }

    uint32_t page_index;
    const ap_diag_page_slot_t *slot;

    page_index = pagebuf->ready_queue[pagebuf->ready_tail];
    if (page_index >= pagebuf->page_count)
    {
        return -2;
    }

    slot = &pagebuf->pages[page_index];
    if (slot->state != AP_DIAG_PAGE_STATE_SEALED)
    {
        return -3;
    }

    *view = &slot->view;
    *payload = ap_diag_pagebuf_page_payload(pagebuf, page_index);
    *payload_len = slot->used_len;
    return 0;
}

void ap_diag_pagebuf_pop_ready(ap_diag_pagebuf_t *pagebuf)
{
    uint32_t page_index;

    if ((pagebuf == NULL) || (pagebuf->ready_count == 0U))
    {
        return;
    }

    page_index = ap_diag_pagebuf_remove_ready_at(pagebuf, 0U);
    ap_diag_pagebuf_reset_slot(&pagebuf->pages[page_index]);
}

void ap_diag_pagebuf_set_consumer_mask(ap_diag_pagebuf_t *pagebuf, uint32_t consumer_mask)
{
    if (pagebuf == NULL)
    {
        return;
    }

    pagebuf->consumer_mask = consumer_mask;
}

uint32_t ap_diag_pagebuf_get_consumer_mask(const ap_diag_pagebuf_t *pagebuf)
{
    if (pagebuf == NULL)
    {
        return 0U;
    }

    return pagebuf->consumer_mask;
}

int ap_diag_pagebuf_peek_ready_for(const ap_diag_pagebuf_t *pagebuf,
                                   uint32_t consumer_mask,
                                   const ap_diag_page_view_t **view,
                                   const uint8_t **payload,
                                   uint32_t *payload_len)
{
    uint32_t ready_pos;

    if ((pagebuf == NULL) || (view == NULL) || (payload == NULL) || (payload_len == NULL))
    {
        return -1;
    }

    *view = NULL;
    *payload = NULL;
    *payload_len = 0U;

    if ((consumer_mask == 0U) || (pagebuf->ready_count == 0U))
    {
        return 0;
    }

    for (ready_pos = 0U; ready_pos < pagebuf->ready_count; ready_pos++)
    {
        uint32_t page_index = ap_diag_pagebuf_ready_pos_to_index(pagebuf, ready_pos);
        const ap_diag_page_slot_t *slot;

        if (page_index >= pagebuf->page_count)
        {
            return -2;
        }

        slot = &pagebuf->pages[page_index];
        if (slot->state != AP_DIAG_PAGE_STATE_SEALED)
        {
            return -3;
        }

        if (((slot->consumer_mask & consumer_mask) != 0U) &&
            ((slot->consumed_mask & consumer_mask) == 0U))
        {
            *view = &slot->view;
            *payload = ap_diag_pagebuf_page_payload(pagebuf, page_index);
            *payload_len = slot->used_len;
            return 0;
        }
    }

    return 0;
}

int ap_diag_pagebuf_peek_ready_after_seq(const ap_diag_pagebuf_t *pagebuf,
                                         uint32_t after_seq,
                                         const ap_diag_page_view_t **view,
                                         const uint8_t **payload,
                                         uint32_t *payload_len)
{
    uint32_t ready_pos;
    const ap_diag_page_slot_t *best_slot = NULL;
    uint32_t best_index = 0U;

    if ((pagebuf == NULL) || (view == NULL) || (payload == NULL) || (payload_len == NULL))
    {
        return -1;
    }

    *view = NULL;
    *payload = NULL;
    *payload_len = 0U;

    for (ready_pos = 0U; ready_pos < pagebuf->ready_count; ready_pos++)
    {
        uint32_t page_index = ap_diag_pagebuf_ready_pos_to_index(pagebuf, ready_pos);
        const ap_diag_page_slot_t *slot;

        if (page_index >= pagebuf->page_count)
        {
            return -2;
        }

        slot = &pagebuf->pages[page_index];
        if (slot->state != AP_DIAG_PAGE_STATE_SEALED)
        {
            return -3;
        }
        if ((slot->view.seq > after_seq) &&
            ((best_slot == NULL) || (slot->view.seq < best_slot->view.seq)))
        {
            best_slot = slot;
            best_index = page_index;
        }
    }

    if (best_slot != NULL)
    {
        *view = &best_slot->view;
        *payload = ap_diag_pagebuf_page_payload(pagebuf, best_index);
        *payload_len = best_slot->used_len;
    }
    return 0;
}

static uint32_t ap_diag_page_sent_len(const ap_diag_page_slot_t *slot, uint32_t attached)
{
    return attached ? slot->attached_sent_len : slot->sent_len;
}

int ap_diag_pagebuf_peek_unsent(const ap_diag_pagebuf_t *pagebuf,
                                uint32_t attached,
                                const ap_diag_page_view_t **view,
                                const uint8_t **payload,
                                uint32_t *payload_len,
                                uint32_t *sent_end)
{
    const ap_diag_page_slot_t *best_slot = NULL;
    uint32_t best_index = 0U;
    uint32_t index;

    if ((pagebuf == NULL) || (view == NULL) || (payload == NULL) ||
        (payload_len == NULL) || (sent_end == NULL))
    {
        return -1;
    }

    *view = NULL;
    *payload = NULL;
    *payload_len = 0U;
    *sent_end = 0U;

    for (index = 0U; index < pagebuf->page_count; index++)
    {
        const ap_diag_page_slot_t *slot = &pagebuf->pages[index];

        if (((slot->state != AP_DIAG_PAGE_STATE_FILLING) &&
             (slot->state != AP_DIAG_PAGE_STATE_SEALED)) ||
            (slot->used_len <= ap_diag_page_sent_len(slot, attached)))
        {
            continue;
        }
        if ((best_slot == NULL) || (slot->view.seq < best_slot->view.seq))
        {
            best_slot = slot;
            best_index = index;
        }
    }

    if (best_slot != NULL)
    {
        uint32_t start = ap_diag_page_sent_len(best_slot, attached);
        *view = &best_slot->view;
        *payload = ap_diag_pagebuf_page_payload(pagebuf, best_index) + start;
        *payload_len = best_slot->used_len - start;
        *sent_end = best_slot->used_len;
    }
    return 0;
}

int ap_diag_pagebuf_mark_sent(ap_diag_pagebuf_t *pagebuf,
                              uint32_t attached,
                              uint32_t page_seq,
                              uint32_t sent_end)
{
    uint32_t index;

    if ((pagebuf == NULL) || (page_seq == 0U))
    {
        return -1;
    }

    for (index = 0U; index < pagebuf->page_count; index++)
    {
        ap_diag_page_slot_t *slot = &pagebuf->pages[index];

        if (((slot->state != AP_DIAG_PAGE_STATE_FILLING) &&
             (slot->state != AP_DIAG_PAGE_STATE_SEALED)) ||
            (slot->view.seq != page_seq))
        {
            continue;
        }
        if ((sent_end < ap_diag_page_sent_len(slot, attached)) || (sent_end > slot->used_len))
        {
            return -2;
        }

        if (attached)
        {
            slot->attached_sent_len = sent_end;
        }
        if (sent_end > slot->sent_len)
        {
            slot->sent_len = sent_end;
        }
        if ((slot->state == AP_DIAG_PAGE_STATE_SEALED) &&
            (slot->sent_len == slot->used_len))
        {
            slot->consumed_mask |= slot->consumer_mask;
        }
        return 0;
    }

    return -3;
}

uint32_t ap_diag_pagebuf_has_unsent(const ap_diag_pagebuf_t *pagebuf, uint32_t attached)
{
    uint32_t index;

    if (pagebuf == NULL)
    {
        return 0U;
    }

    for (index = 0U; index < pagebuf->page_count; index++)
    {
        const ap_diag_page_slot_t *slot = &pagebuf->pages[index];

        if (((slot->state == AP_DIAG_PAGE_STATE_FILLING) ||
             (slot->state == AP_DIAG_PAGE_STATE_SEALED)) &&
            (slot->used_len > ap_diag_page_sent_len(slot, attached)))
        {
            return 1U;
        }
    }

    return 0U;
}

void ap_diag_pagebuf_consume_for(ap_diag_pagebuf_t *pagebuf, uint32_t consumer_mask)
{
    uint32_t ready_pos;

    if ((pagebuf == NULL) || (consumer_mask == 0U) || (pagebuf->ready_count == 0U))
    {
        return;
    }

    for (ready_pos = 0U; ready_pos < pagebuf->ready_count; ready_pos++)
    {
        uint32_t page_index = ap_diag_pagebuf_ready_pos_to_index(pagebuf, ready_pos);
        ap_diag_page_slot_t *slot;

        if (page_index >= pagebuf->page_count)
        {
            return;
        }

        slot = &pagebuf->pages[page_index];
        if (((slot->consumer_mask & consumer_mask) == 0U) ||
            ((slot->consumed_mask & consumer_mask) != 0U))
        {
            continue;
        }

        slot->consumed_mask |= (slot->consumer_mask & consumer_mask);
        if (((slot->consumed_mask & slot->consumer_mask) == slot->consumer_mask) &&
            ((pagebuf->cfg.flags & AP_DIAG_PAGEBUF_FLAG_RETAIN_HISTORY) == 0U))
        {
            page_index = ap_diag_pagebuf_remove_ready_at(pagebuf, ready_pos);
            ap_diag_pagebuf_reset_slot(&pagebuf->pages[page_index]);
        }
        return;
    }
}

uint32_t ap_diag_pagebuf_ready_count(const ap_diag_pagebuf_t *pagebuf)
{
    if (pagebuf == NULL)
    {
        return 0U;
    }

    return pagebuf->ready_count;
}

uint32_t ap_diag_pagebuf_current_used(const ap_diag_pagebuf_t *pagebuf)
{
    const ap_diag_page_slot_t *slot;

    if ((pagebuf == NULL) || (pagebuf->fill_page >= pagebuf->page_count))
    {
        return 0U;
    }

    slot = &pagebuf->pages[pagebuf->fill_page];
    if (slot->state != AP_DIAG_PAGE_STATE_FILLING)
    {
        return 0U;
    }

    return slot->used_len;
}

uint32_t ap_diag_pagebuf_current_age_ms(const ap_diag_pagebuf_t *pagebuf)
{
    const ap_diag_page_slot_t *slot;

    if ((pagebuf == NULL) || (pagebuf->fill_page >= pagebuf->page_count))
    {
        return 0U;
    }

    slot = &pagebuf->pages[pagebuf->fill_page];
    if ((slot->state != AP_DIAG_PAGE_STATE_FILLING) || (slot->used_len == 0U))
    {
        return 0U;
    }

    return ap_diag_pagebuf_now_ms() - slot->view.timestamp_ms;
}

uint32_t ap_diag_pagebuf_free_space(const ap_diag_pagebuf_t *pagebuf)
{
    uint32_t free_bytes;
    uint32_t i;

    if (pagebuf == NULL)
    {
        return 0U;
    }

    free_bytes = 0U;
    for (i = 0U; i < pagebuf->page_count; i++)
    {
        const ap_diag_page_slot_t *slot = &pagebuf->pages[i];
        if (slot->state == AP_DIAG_PAGE_STATE_FREE)
        {
            free_bytes += ap_diag_pagebuf_payload_capacity_internal(pagebuf);
        }
        else if (slot->state == AP_DIAG_PAGE_STATE_FILLING)
        {
            uint32_t used = slot->used_len;
            if (used < ap_diag_pagebuf_payload_capacity_internal(pagebuf))
            {
                free_bytes += (ap_diag_pagebuf_payload_capacity_internal(pagebuf) - used);
            }
        }
    }

    return free_bytes;
}

uint32_t ap_diag_pagebuf_payload_capacity(const ap_diag_pagebuf_t *pagebuf)
{
    if (pagebuf == NULL)
    {
        return 0U;
    }

    return ap_diag_pagebuf_payload_capacity_internal(pagebuf);
}

uint32_t ap_diag_pagebuf_page_count(const ap_diag_pagebuf_t *pagebuf)
{
    if (pagebuf == NULL)
    {
        return 0U;
    }

    return pagebuf->page_count;
}

int ap_diag_pagebuf_snapshot_page(const ap_diag_pagebuf_t *pagebuf,
                                  uint32_t page_index,
                                  uint32_t prefix_len,
                                  ap_diag_page_snapshot_t *snapshot)
{
    const ap_diag_page_slot_t *slot;
    const uint8_t *payload;
    uint32_t copy_len;

    if ((pagebuf == NULL) || (snapshot == NULL) || (page_index >= pagebuf->page_count))
    {
        return -1;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    slot = &pagebuf->pages[page_index];
    payload = ap_diag_pagebuf_page_payload(pagebuf, page_index);
    snapshot->view = slot->view;
    snapshot->state = slot->state;
    snapshot->page_addr = (uintptr_t)(pagebuf->cfg.storage + (page_index * pagebuf->cfg.page_size));
    snapshot->payload_addr = (uintptr_t)payload;
    snapshot->used_len = slot->used_len;
    snapshot->sent_len = slot->sent_len;
    snapshot->reserved_len = slot->reserved_len;
    snapshot->consumer_mask = slot->consumer_mask;
    snapshot->consumed_mask = slot->consumed_mask;

    if (prefix_len > AP_DIAG_PAGEBUF_SNAPSHOT_PREFIX_MAX)
    {
        prefix_len = AP_DIAG_PAGEBUF_SNAPSHOT_PREFIX_MAX;
    }
    copy_len = (slot->used_len < prefix_len) ? slot->used_len : prefix_len;
    if ((payload != NULL) && (copy_len != 0U))
    {
        memcpy(snapshot->prefix, payload, copy_len);
        snapshot->prefix_len = copy_len;
    }

    return 0;
}

uint8_t *ap_diag_pagebuf_payload_prepend(const ap_diag_pagebuf_t *pagebuf,
                                         const uint8_t *payload,
                                         uint32_t prefix_len)
{
    uintptr_t storage_addr;
    uintptr_t payload_addr;
    uint32_t page_offset;

    if ((pagebuf == NULL) || (payload == NULL) || (prefix_len > pagebuf->cfg.payload_offset))
    {
        return NULL;
    }

    storage_addr = (uintptr_t)pagebuf->cfg.storage;
    payload_addr = (uintptr_t)payload;
    if ((payload_addr < (storage_addr + pagebuf->cfg.payload_offset)) ||
        (payload_addr >= (storage_addr + pagebuf->cfg.storage_size)))
    {
        return NULL;
    }

    page_offset = (uint32_t)(payload_addr - storage_addr - pagebuf->cfg.payload_offset);
    if ((page_offset % pagebuf->cfg.page_size) != 0U)
    {
        return NULL;
    }

    return (uint8_t *)payload - prefix_len;
}
