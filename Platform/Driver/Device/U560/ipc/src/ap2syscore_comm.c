/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap2syscore_comm.c
Description : Communication between the AP and system core.
History:
***************************************************************************/

#include "ap2syscore_comm.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "mem_share.h"
#include "u560_addr.h"
#include "u560_vserial.h"
#include "virtio_amp.h"
#include "u560_vsleep_profile.h"

#define AP2SYSCORE_COMM_RX_STASH_SIZE    256u
#define AP2SYSCORE_COMM_MAX_FRAME_SIZE   256u
#define AP2SYSCORE_COMM_MAX_MSG_ROUTES   16u
#define AP2SYSCORE_COMM_RX_TASK_STACK    (configMINIMAL_STACK_SIZE * 2u)
#define AP2SYSCORE_COMM_RX_TASK_PRIORITY (configMAX_PRIORITIES - 2)
#define AP2SYSCORE_COMM_PING_TIMEOUT_MS  1000u
#define AP2SYSCORE_COMM_PING_POLL_MS     10u
#define AP2SYSCORE_COMM_PS_WAKE_RETRY_MS 10u

typedef struct
{
    ap2syscore_comm_rx_handler_t handler;
    void *ctx;
} ap2syscore_comm_client_t;

typedef struct
{
    uint16_t msg_id;
    uint32_t client_bitmap;
} ap2syscore_comm_msg_route_t;

typedef struct
{
    uint32_t next_seq;
    uint32_t pending_seq;
    uint32_t pending;
    uint32_t last_rx_value;
    uint32_t last_rx_seq;
    uint32_t last_rx_len;
} ap2syscore_comm_ping_state_t;

static ap2syscore_comm_client_t s_clients[AP2SYSCORE_COMM_CLIENT_MAX];
static ap2syscore_comm_msg_route_t s_msg_routes[AP2SYSCORE_COMM_MAX_MSG_ROUTES];
static ap2syscore_comm_ping_state_t s_ping_state;
static uint8_t s_rx_stash[AP2SYSCORE_COMM_RX_STASH_SIZE];
static uint32_t s_rx_stash_len;
static TaskHandle_t s_rx_task;
static uint32_t s_initialized;
static uint32_t s_ready;
static TickType_t s_ps_wake_last_tick;
static uint32_t s_ps_wake_last_tick_valid;
static uint32_t s_ps_wake_enabled;

_Static_assert(AP2SYSCORE_COMM_CLIENT_MAX <= 32,
               "AP2SYSCORE client bitmap exceeds 32 bits");

static int prvClientIsValid(ap2syscore_comm_client_id_t client_id)
{
    return ((uint32_t)client_id < (uint32_t)AP2SYSCORE_COMM_CLIENT_MAX) ? 1 : 0;
}

static uint32_t prvClientBit(ap2syscore_comm_client_id_t client_id)
{
    return 1u << (uint32_t)client_id;
}

static TickType_t prvMsToTicks(uint32_t timeout_ms)
{
    TickType_t ticks = pdMS_TO_TICKS(timeout_ms);

    if ((timeout_ms != 0u) && (ticks == 0u))
    {
        ticks = 1u;
    }

    return ticks;
}

static void prvMoveBytesLeft(uint8_t *buf, uint32_t used_bytes, uint32_t consume_bytes)
{
    if ((consume_bytes >= used_bytes) || (consume_bytes == 0u))
    {
        return;
    }

    memmove(buf, buf + consume_bytes, used_bytes - consume_bytes);
}

static void prvHandlePong(const void *payload, uint16_t len)
{
    taskENTER_CRITICAL();
    s_ping_state.last_rx_len = len;

    if (len == sizeof(bw_m3a7_msg_3u32_t))
    {
        bw_m3a7_msg_3u32_t msg;

        memcpy(&msg, payload, sizeof(msg));
        s_ping_state.last_rx_value = msg.para0;
        s_ping_state.last_rx_seq = msg.para1;
        if ((s_ping_state.pending != 0u) && (msg.para1 == s_ping_state.pending_seq))
        {
            s_ping_state.pending = 0u;
        }
    }
    else
    {
        s_ping_state.last_rx_value = 0u;
        s_ping_state.last_rx_seq = 0u;
    }
    taskEXIT_CRITICAL();
}

/* WAKE_PS is an internal side-effect of another AP-to-CP transport. It must
 * not be counted as a second user message for the frame that triggered wake. */
static int prvIsProfiledUserMessage(uint16_t msg_id)
{
    return (msg_id != BW_M3A7_MSG_WAKE_PS) ? 1 : 0;
}

static int prvWriteFrame(uint16_t msg_id, const void *payload, uint16_t len)
{
    bw_m3a7_msg_hdr_t hdr;
    uint8_t frame[AP2SYSCORE_COMM_MAX_FRAME_SIZE];
    size_t total_len;
    int rc;

    if ((len != 0u) && (payload == (const void *)0))
    {
        return -22;
    }
    if (s_ready == 0u)
    {
        return -100;
    }

    total_len = sizeof(hdr) + (size_t)len;
    if (total_len > sizeof(frame))
    {
        return -22;
    }

    hdr.magic = BW_M3A7_MSG_MAGIC;
    hdr.type = msg_id;
    hdr.len = len;
    memcpy(frame, &hdr, sizeof(hdr));
    if (len != 0u)
    {
        memcpy(frame + sizeof(hdr), payload, len);
    }

    rc = u560_vserial_write_frame(U560_VSERIAL_LINE_SYS, frame, total_len);
    if (rc == -2)
    {
        return -1;
    }
    if ((rc == 0) && (prvIsProfiledUserMessage(msg_id) != 0))
    {
        uint32_t rrc_state = (uint32_t)getChipCommonMemShrCtrl()->extent_vec[CHIP_EXTENT_CP_RRC_STATE_INDEX];

        u560_vsleep_profile_note_ap2cp_message((uint32_t)msg_id, (uint32_t)len, rrc_state);
    }

    /* s_ready represents a successfully initialized SYS transport. A single
     * -1 from vserial can occur while warm-wake reinitialization is in flight;
     * keep the channel available so the next write_msg/write_msg_wait retry can
     * recover without waiting for another explicit ap2syscore_comm_reinit(). */
    return rc;
}

int ap2syscore_comm_write_msg(uint16_t msg_id, const void *payload, uint16_t len)
{
    return prvWriteFrame(msg_id, payload, len);
}

int ap2syscore_comm_write_msg_wait(uint16_t msg_id,
                                    const void *payload,
                                    uint16_t len,
                                    uint32_t timeout_ms)
{
    TickType_t start_tick = xTaskGetTickCount();
    int rc;

    do
    {
        rc = ap2syscore_comm_write_msg(msg_id, payload, len);
        if (rc != -1)
        {
            return rc;
        }
        if (timeout_ms == 0u)
        {
            return rc;
        }

        vTaskDelay(1u);
    } while (((uint32_t)((xTaskGetTickCount() - start_tick) * portTICK_PERIOD_MS)) < timeout_ms);

    return -1;
}

int ap2syscore_comm_write_msg_3u32(uint16_t msg_id,
                                    uint32_t para0,
                                    uint32_t para1,
                                    uint32_t para2)
{
    bw_m3a7_msg_3u32_t payload;

    payload.para0 = para0;
    payload.para1 = para1;
    payload.para2 = para2;
    return ap2syscore_comm_write_msg(msg_id, &payload, (uint16_t)sizeof(payload));
}

static void prvDispatchMessage(uint16_t msg_id, const void *payload, uint16_t len)
{
    ap2syscore_comm_client_t callbacks[AP2SYSCORE_COMM_CLIENT_MAX];
    uint32_t callback_count = 0u;
    uint32_t client_bitmap = 0u;
    uint32_t i;

    if ((len != 0u) && (payload == (const void *)0))
    {
        return;
    }

    if (msg_id == BW_M3A7_MSG_PING)
    {
        (void)ap2syscore_comm_write_msg(BW_M3A7_MSG_PONG, payload, len);
        return;
    }
    if (msg_id == BW_M3A7_MSG_PONG)
    {
        prvHandlePong(payload, len);
        return;
    }

    taskENTER_CRITICAL();
    for (i = 0u; i < AP2SYSCORE_COMM_MAX_MSG_ROUTES; i++)
    {
        if ((s_msg_routes[i].client_bitmap != 0u) &&
            (s_msg_routes[i].msg_id == msg_id))
        {
            client_bitmap = s_msg_routes[i].client_bitmap;
            break;
        }
    }

    for (i = 0u; i < (uint32_t)AP2SYSCORE_COMM_CLIENT_MAX; i++)
    {
        if (((client_bitmap & (1u << i)) != 0u) &&
            (s_clients[i].handler != (ap2syscore_comm_rx_handler_t)0))
        {
            callbacks[callback_count++] = s_clients[i];
        }
    }
    taskEXIT_CRITICAL();

    for (i = 0u; i < callback_count; i++)
    {
        callbacks[i].handler(msg_id, payload, len, callbacks[i].ctx);
    }
}

static void prvProcessRxStash(void)
{
    while (s_rx_stash_len >= sizeof(bw_m3a7_msg_hdr_t))
    {
        bw_m3a7_msg_hdr_t hdr;
        uint32_t total_len;

        memcpy(&hdr, s_rx_stash, sizeof(hdr));
        if (hdr.magic != BW_M3A7_MSG_MAGIC)
        {
            prvMoveBytesLeft(s_rx_stash, s_rx_stash_len, 1u);
            s_rx_stash_len--;
            continue;
        }

        total_len = (uint32_t)sizeof(hdr) + (uint32_t)hdr.len;
        if (total_len > sizeof(s_rx_stash))
        {
            prvMoveBytesLeft(s_rx_stash, s_rx_stash_len, 1u);
            s_rx_stash_len--;
            continue;
        }
        if (s_rx_stash_len < total_len)
        {
            return;
        }

        prvDispatchMessage(hdr.type, s_rx_stash + sizeof(hdr), hdr.len);
        prvMoveBytesLeft(s_rx_stash, s_rx_stash_len, total_len);
        s_rx_stash_len -= total_len;
    }
}

static void prvDrainRx(void)
{
    uint8_t rx_buf[64];
    int nread;

    do
    {
        nread = u560_vserial_read(U560_VSERIAL_LINE_SYS, rx_buf, sizeof(rx_buf), 0u);
        if (nread < 0)
        {
            /* A partial frame cannot survive a lower-layer reinitialization,
             * but a transient RX error must not permanently close the channel. */
            s_rx_stash_len = 0u;
            return;
        }
        if (nread > 0)
        {
            uint32_t i;

            for (i = 0u; i < (uint32_t)nread; i++)
            {
                if (s_rx_stash_len >= sizeof(s_rx_stash))
                {
                    s_rx_stash_len = 0u;
                }
                s_rx_stash[s_rx_stash_len++] = rx_buf[i];
                prvProcessRxStash();
            }
        }
    } while (nread > 0);
}

static void prvRxTask(void *arg)
{
    (void)arg;

    for (;;)
    {
        /* Drain before blocking so data received before the scheduler starts is handled. */
        if (s_ready != 0u)
        {
            prvDrainRx();
        }
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

static BaseType_t prvRxNotify(int line_id, void *arg)
{
    BaseType_t higher_priority_task_woken = pdFALSE;

    (void)line_id;
    (void)arg;

    if ((s_rx_task != (TaskHandle_t)0) &&
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        vTaskNotifyGiveFromISR(s_rx_task, &higher_priority_task_woken);
    }

    return higher_priority_task_woken;
}

int ap2syscore_comm_init(void)
{
    int rc;

    if (s_initialized != 0u)
    {
        ap2syscore_comm_reinit();
        return ap2syscore_comm_is_ready() != 0 ? 0 : -1;
    }

    memset(s_clients, 0, sizeof(s_clients));
    memset(s_msg_routes, 0, sizeof(s_msg_routes));
    memset(&s_ping_state, 0, sizeof(s_ping_state));
    s_rx_stash_len = 0u;
    s_ready = 0u;
    s_ps_wake_last_tick = 0u;
    s_ps_wake_last_tick_valid = 0u;
    s_ps_wake_enabled = 0u;
    /*
     * The hook is installed unconditionally but stays inert until
     * "cpdslp en" arms it.
     */
    virtio_amp_set_ap2cp_wake_hook(ap2syscore_comm_notify_ps_wake, NULL);
    ap2syscore_comm_reinit();
    if (s_ready == 0u)
    {
        return -1;
    }

    rc = u560_vserial_register_rx_notify(U560_VSERIAL_LINE_SYS, prvRxNotify, NULL);
    if (rc != 0)
    {
        s_ready = 0u;
        return -2;
    }

    if (xTaskCreate(prvRxTask,
                    "ap2sys_rx",
                    AP2SYSCORE_COMM_RX_TASK_STACK,
                    NULL,
                    AP2SYSCORE_COMM_RX_TASK_PRIORITY,
                    &s_rx_task) != pdPASS)
    {
        (void)u560_vserial_register_rx_notify(U560_VSERIAL_LINE_SYS, NULL, NULL);
        s_ready = 0u;
        return -3;
    }

    s_initialized = 1u;
    return 0;
}

void ap2syscore_comm_reinit(void)
{
    u560_vserial_diag_t diag;

    s_rx_stash_len = 0u;
    taskENTER_CRITICAL();
    s_ping_state.pending = 0u;
    taskEXIT_CRITICAL();
    s_ready = ((u560_vserial_get_diag(U560_VSERIAL_LINE_SYS, &diag) == 0) &&
               (diag.initialized != 0)) ? 1u : 0u;

    if ((s_rx_task != (TaskHandle_t)0) &&
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        (void)xTaskNotifyGive(s_rx_task);
    }
}

int ap2syscore_comm_is_ready(void)
{
    return ((s_ready != 0u) && (s_rx_task != (TaskHandle_t)0)) ? 1 : 0;
}

int ap2syscore_comm_register_client(ap2syscore_comm_client_id_t client_id,
                                    ap2syscore_comm_rx_handler_t handler,
                                    void *ctx)
{
    if ((prvClientIsValid(client_id) == 0) ||
        (handler == (ap2syscore_comm_rx_handler_t)0))
    {
        return -1;
    }

    taskENTER_CRITICAL();
    if (s_clients[client_id].handler != (ap2syscore_comm_rx_handler_t)0)
    {
        taskEXIT_CRITICAL();
        return -2;
    }
    s_clients[client_id].handler = handler;
    s_clients[client_id].ctx = ctx;
    taskEXIT_CRITICAL();

    return 0;
}

int ap2syscore_comm_unregister_client(ap2syscore_comm_client_id_t client_id)
{
    uint32_t client_bit;
    uint32_t i;

    if (prvClientIsValid(client_id) == 0)
    {
        return -1;
    }

    client_bit = prvClientBit(client_id);
    taskENTER_CRITICAL();
    if (s_clients[client_id].handler == (ap2syscore_comm_rx_handler_t)0)
    {
        taskEXIT_CRITICAL();
        return -1;
    }
    memset(&s_clients[client_id], 0, sizeof(s_clients[client_id]));
    for (i = 0u; i < AP2SYSCORE_COMM_MAX_MSG_ROUTES; i++)
    {
        if ((s_msg_routes[i].client_bitmap & client_bit) != 0u)
        {
            s_msg_routes[i].client_bitmap &= ~client_bit;
            if (s_msg_routes[i].client_bitmap == 0u)
            {
                s_msg_routes[i].msg_id = 0u;
            }
        }
    }
    taskEXIT_CRITICAL();

    return 0;
}

int ap2syscore_comm_subscribe(ap2syscore_comm_client_id_t client_id,
                               uint16_t msg_id)
{
    uint32_t client_bit;
    uint32_t i;

    if ((prvClientIsValid(client_id) == 0) ||
        (msg_id == BW_M3A7_MSG_PING) ||
        (msg_id == BW_M3A7_MSG_PONG))
    {
        return -1;
    }

    client_bit = prvClientBit(client_id);
    taskENTER_CRITICAL();
    if (s_clients[client_id].handler == (ap2syscore_comm_rx_handler_t)0)
    {
        taskEXIT_CRITICAL();
        return -2;
    }
    for (i = 0u; i < AP2SYSCORE_COMM_MAX_MSG_ROUTES; i++)
    {
        if ((s_msg_routes[i].client_bitmap != 0u) &&
            (s_msg_routes[i].msg_id == msg_id))
        {
            s_msg_routes[i].client_bitmap |= client_bit;
            taskEXIT_CRITICAL();
            return 0;
        }
    }
    for (i = 0u; i < AP2SYSCORE_COMM_MAX_MSG_ROUTES; i++)
    {
        if (s_msg_routes[i].client_bitmap == 0u)
        {
            s_msg_routes[i].msg_id = msg_id;
            s_msg_routes[i].client_bitmap = client_bit;
            taskEXIT_CRITICAL();
            return 0;
        }
    }
    taskEXIT_CRITICAL();

    return -3;
}

int ap2syscore_comm_unsubscribe(ap2syscore_comm_client_id_t client_id,
                                 uint16_t msg_id)
{
    uint32_t client_bit;
    uint32_t i;

    if (prvClientIsValid(client_id) == 0)
    {
        return -1;
    }

    client_bit = prvClientBit(client_id);
    taskENTER_CRITICAL();
    for (i = 0u; i < AP2SYSCORE_COMM_MAX_MSG_ROUTES; i++)
    {
        if ((s_msg_routes[i].client_bitmap != 0u) &&
            (s_msg_routes[i].msg_id == msg_id))
        {
            s_msg_routes[i].client_bitmap &= ~client_bit;
            if (s_msg_routes[i].client_bitmap == 0u)
            {
                s_msg_routes[i].msg_id = 0u;
            }
            taskEXIT_CRITICAL();
            return 0;
        }
    }
    taskEXIT_CRITICAL();

    return -2;
}

int ap2syscore_comm_ping(uint32_t value,
                         uint32_t timeout_ms,
                         uint32_t *reply_value_out,
                         uint32_t *reply_seq_out)
{
    bw_m3a7_msg_3u32_t payload;
    TickType_t start_tick;
    TickType_t timeout_ticks;
    int rc;

    if (timeout_ms == 0u)
    {
        timeout_ms = AP2SYSCORE_COMM_PING_TIMEOUT_MS;
    }

    taskENTER_CRITICAL();
    payload.para0 = value;
    payload.para1 = s_ping_state.next_seq++;
    payload.para2 = 0u;
    s_ping_state.pending_seq = payload.para1;
    s_ping_state.pending = 1u;
    s_ping_state.last_rx_len = 0u;
    taskEXIT_CRITICAL();

    rc = ap2syscore_comm_write_msg(BW_M3A7_MSG_PING, &payload, (uint16_t)sizeof(payload));
    if (rc != 0)
    {
        taskENTER_CRITICAL();
        s_ping_state.pending = 0u;
        taskEXIT_CRITICAL();
        return rc;
    }

    start_tick = xTaskGetTickCount();
    timeout_ticks = prvMsToTicks(timeout_ms);
    for (;;)
    {
        uint32_t pending;
        uint32_t reply_value;
        uint32_t reply_seq;

        taskENTER_CRITICAL();
        pending = s_ping_state.pending;
        reply_value = s_ping_state.last_rx_value;
        reply_seq = s_ping_state.last_rx_seq;
        taskEXIT_CRITICAL();

        if (pending == 0u)
        {
            if (reply_value_out != (uint32_t *)0)
            {
                *reply_value_out = reply_value;
            }
            if (reply_seq_out != (uint32_t *)0)
            {
                *reply_seq_out = reply_seq;
            }
            return 0;
        }

        if ((xTaskGetTickCount() - start_tick) >= timeout_ticks)
        {
            taskENTER_CRITICAL();
            s_ping_state.pending = 0u;
            taskEXIT_CRITICAL();
            return -110;
        }

        vTaskDelay(prvMsToTicks(AP2SYSCORE_COMM_PING_POLL_MS));
    }
}

#if (U560_AP2CP_WAKE_PS_ENABLE != 0)
int ap2syscore_comm_request_ps_wake(void)
{
    chip_common_mem_share_ctl_t *share_ctl = getChipCommonMemShrCtrl();
    volatile uint32_t *sleep_flags = chip_get_sleep_flags_base(share_ctl);
    TickType_t now;
    TickType_t retry_ticks;

    /* Inert until "cpdslp en" arms it. */
    if (s_ps_wake_enabled == 0u)
    {
        return 0;
    }

    if (sleep_flags == (volatile uint32_t *)0)
    {
        return -pdFREERTOS_ERRNO_ENODEV;
    }
    if (sleep_flags[CHIP_SLEEP_FLAGS_PS_STATUS_OFFSET / sizeof(uint32_t)] !=
        CHIP_CORE_STATUS_PS_WHILE_WFI)
    {
        s_ps_wake_last_tick_valid = 0u;
        return 0;
    }

    retry_ticks = prvMsToTicks(AP2SYSCORE_COMM_PS_WAKE_RETRY_MS);
    now = xTaskGetTickCount();
    if ((s_ps_wake_last_tick_valid != 0u) &&
        ((now - s_ps_wake_last_tick) < retry_ticks))
    {
        return 0;
    }

    s_ps_wake_last_tick = now;
    s_ps_wake_last_tick_valid = 1u;

    /*
     * Bare A7M3 doorbell bit 1: CM3 wakes PS on its own.  No SYS vserial
     * frame is produced, so bit 0 stays dedicated to vserial TX kicks.
     */
    *(volatile uint32_t *)(uintptr_t)U560_ICC_A7M3_TRIGGER_SET_ADDR =
        U560_ICC_A7M3_WAKE_PS_BIT;
    /* Count only real wake requests, i.e. after the WHILE_WFI check and the
     * retry gate above, so it can be diffed against CM3 a7wakestat wakebit. */
    u560_vsleep_profile_note_ap2cm3_wakebit();
    return 0;
}

void ap2syscore_comm_notify_ps_wake(uintptr_t irq_tx_base,
                                     uint32_t set_offset,
                                     uint32_t mask,
                                     void *ctx)
{
    (void)irq_tx_base;
    (void)set_offset;
    (void)mask;
    (void)ctx;

    if (s_ps_wake_enabled == 0u)
    {
        return;
    }

    (void)ap2syscore_comm_request_ps_wake();
}
#else
int ap2syscore_comm_request_ps_wake(void)
{
    return 0;
}

void ap2syscore_comm_notify_ps_wake(uintptr_t irq_tx_base,
                                     uint32_t set_offset,
                                     uint32_t mask,
                                     void *ctx)
{
    (void)irq_tx_base;
    (void)set_offset;
    (void)mask;
    (void)ctx;
}
#endif

void ap2syscore_comm_set_wake_ps_enabled(int enabled)
{
    s_ps_wake_enabled = (enabled != 0) ? 1u : 0u;
    if (s_ps_wake_enabled == 0u)
    {
        s_ps_wake_last_tick_valid = 0u;
    }
}

int ap2syscore_comm_get_wake_ps_enabled(void)
{
    return (s_ps_wake_enabled != 0u) ? 1 : 0;
}

void ap2syscore_comm_get_diag(ap2syscore_comm_diag_t *diag)
{
    u560_vserial_diag_t vserial_diag;

    if (diag == (ap2syscore_comm_diag_t *)0)
    {
        return;
    }

    if (u560_vserial_get_diag(U560_VSERIAL_LINE_SYS, &vserial_diag) != 0)
    {
        memset(diag, 0, sizeof(*diag));
        return;
    }

    diag->tx_write = vserial_diag.tx_write;
    diag->tx_read = vserial_diag.tx_read;
    diag->rx_write = vserial_diag.rx_write;
    diag->rx_read = vserial_diag.rx_read;
    diag->ctrl_magic = vserial_diag.ctrl_magic;
    diag->ready = ap2syscore_comm_is_ready();
}
