/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_vserial.c
Description : Virtual serial channels for interprocessor communication.
History:
***************************************************************************/

#include "u560_vserial.h"

#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "bsp_gic.h"
#include "u560_addr.h"
#include "u560_cpcomm.h"
#include "u560_vsleep_profile.h"
#include "ap2syscore_comm.h"

#define U560_VSERIAL_MAGIC  0x74726976u

typedef struct
{
    /* All four indices are always published masked (0..buf_size-1); readers
     * derive the in-flight count via (w - r) mod size.  Producers must keep
     * one slot empty (max in-flight = buf_size-1).  Reset to 0/0/0/0 is a
     * valid state any peer adopts on its next access. */
    volatile uint32_t tx_write;
    volatile uint32_t tx_read;
    volatile uint32_t rx_write;
    volatile uint32_t rx_read;
    volatile uint32_t magic;
    volatile uint32_t frirq_cnt;
    volatile uint32_t write_times;
    volatile uint32_t bkirq_cnt;
} u560_vserial_ctrl_t;

typedef struct
{
    const char *name;
    uintptr_t ctrl_base;
    uintptr_t shm_base;
    size_t shm_size;
    uint32_t buf_size;
    uint32_t rx_int_mask;
    uint32_t tx_int_mask;
    uintptr_t tx_kick_set_addr;
    uint8_t tx_mode;
    SemaphoreHandle_t rx_sem;
    SemaphoreHandle_t io_lock;
    uint32_t local_rx_irqs;
    uint32_t local_tx_irqs;
    uint32_t local_rx_bytes;
    uint32_t local_tx_bytes;
    uint32_t read_timeouts;
    uint32_t write_timeouts;
    u560_vserial_rx_notify_t rx_notify;
    void *rx_notify_arg;
    int initialized;
} u560_vserial_port_t;

static u560_vserial_port_t s_ports[U560_VSERIAL_MAX_LINES] =
{
    {
        "at",
        U560_VSERIAL_AT_CTRL_BASE,
        U560_VSERIAL_AT_SHM_BASE,
        U560_VSERIAL_AT_SHM_SIZE,
        U560_VSERIAL_AT_BUF_SIZE,
        U560_VSERIAL_AT_RX_INT_MASK,
        U560_VSERIAL_AT_TX_INT_MASK,
        U560_CPCOMM_AP2CP_SET_REG,
        1u,
        (SemaphoreHandle_t)0,
        (SemaphoreHandle_t)0,
        0u,
        0u,
        0u,
        0u,
        0u,
        0u,
        (u560_vserial_rx_notify_t)0,
        (void *)0,
        0
    },
    {
        "aux",
        U560_VSERIAL_AUX_CTRL_BASE,
        U560_VSERIAL_AUX_SHM_BASE,
        U560_VSERIAL_AUX_SHM_SIZE,
        U560_VSERIAL_AUX_BUF_SIZE,
        U560_VSERIAL_AUX_RX_INT_MASK,
        U560_VSERIAL_AUX_TX_INT_MASK,
        U560_CPCOMM_AP2CP_SET_REG,
        0u,
        (SemaphoreHandle_t)0,
        (SemaphoreHandle_t)0,
        0u,
        0u,
        0u,
        0u,
        0u,
        0u,
        (u560_vserial_rx_notify_t)0,
        (void *)0,
        0
    },
    {
        "sys",
        U560_VSERIAL_SYS_CTRL_BASE,
        U560_VSERIAL_SYS_SHM_BASE,
        U560_VSERIAL_SYS_SHM_SIZE,
        U560_VSERIAL_SYS_BUF_SIZE,
        U560_VSERIAL_SYS_RX_INT_MASK,
        U560_VSERIAL_SYS_TX_INT_MASK,
        /* SYS vserial is serviced by CM3; kick must go to ICC A7M3 doorbell. */
        U560_ICC_A7M3_TRIGGER_SET_ADDR,
        0u,
        (SemaphoreHandle_t)0,
        (SemaphoreHandle_t)0,
        0u,
        0u,
        0u,
        0u,
        0u,
        0u,
        (u560_vserial_rx_notify_t)0,
        (void *)0,
        0
    }
};

static int s_m3a7_sys_irq_initialized;

_Static_assert(U560_VSERIAL_SYS_RX_INT_MASK == U560_ICC_M3A7_VSERIAL_A_BIT,
               "SYS RX mask must match the CM3 M3A7 doorbell bit");
_Static_assert(U560_VSERIAL_SYS_TX_INT_MASK == U560_ICC_M3A7_VSERIAL_A_BIT,
               "SYS TX mask must match the CM3 A7M3 doorbell bit");

static void prvDataBarrier(void)
{
    __asm volatile("dmb sy" : : : "memory");
}

static void prvKickTx(u560_vserial_port_t *port)
{
    uint32_t source = U560_VSLEEP_WAKE_SOURCE_VSERIAL_AUX;

    /* The AT/AUX doorbell reaches PS directly and is lost while PS sits in
     * WFI or the CPSS power domain is off; raise the CM3 wake doorbell first
     * (inert unless armed by "cpdslp en 1", self-throttled to 10ms). */
    (void)ap2syscore_comm_request_ps_wake();

    if (port->tx_kick_set_addr == U560_ICC_A7M3_TRIGGER_SET_ADDR)
    {
        source = U560_VSLEEP_WAKE_SOURCE_VSERIAL_SYS;
    }
    else if (port->tx_mode != 0u)
    {
        source = U560_VSLEEP_WAKE_SOURCE_VSERIAL_AT;
    }

    u560_vsleep_profile_note_ap2cp_doorbell(port->tx_int_mask, source);
    prvDataBarrier();
    *(volatile uint32_t *)(uintptr_t)port->tx_kick_set_addr = port->tx_int_mask;
}

static int prvSchedulerRunning(void)
{
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

static TickType_t prvMsToTicks(uint32_t timeout_ms)
{
    if (timeout_ms == 0u)
    {
        return 0;
    }

    {
        TickType_t ticks = pdMS_TO_TICKS(timeout_ms);

        if (ticks == 0u)
        {
            ticks = 1u;
        }

        return ticks;
    }
}

static uint32_t prvElapsedMs(TickType_t start_tick)
{
    TickType_t elapsed_ticks;

    if (prvSchedulerRunning() == 0)
    {
        return 0u;
    }

    elapsed_ticks = xTaskGetTickCount() - start_tick;
    return (uint32_t)(elapsed_ticks * portTICK_PERIOD_MS);
}

static int prvTimedOut(TickType_t start_tick, uint32_t timeout_ms)
{
    if (timeout_ms == 0u)
    {
        return 1;
    }

    return prvElapsedMs(start_tick) >= timeout_ms;
}

static TickType_t prvRemainingTicks(TickType_t start_tick, uint32_t timeout_ms)
{
    uint32_t elapsed_ms;
    uint32_t remaining_ms;

    if (timeout_ms == 0u)
    {
        return 0u;
    }

    if (prvSchedulerRunning() == 0)
    {
        return 1u;
    }

    elapsed_ms = prvElapsedMs(start_tick);
    if (elapsed_ms >= timeout_ms)
    {
        return 0u;
    }

    remaining_ms = timeout_ms - elapsed_ms;
    return prvMsToTicks(remaining_ms);
}

static void prvSleepOneTick(void)
{
    if (prvSchedulerRunning() != 0)
    {
        vTaskDelay(1u);
    }
    else
    {
        volatile uint32_t i;

        for (i = 0u; i < 20000u; i++)
        {
            __asm volatile("" : : : "memory");
        }
    }
}

static u560_vserial_port_t *prvGetPort(int line_id)
{
    if (line_id < 0 || line_id >= U560_VSERIAL_MAX_LINES)
    {
        return (u560_vserial_port_t *)0;
    }

    return &s_ports[line_id];
}

static u560_vserial_ctrl_t *prvGetCtrl(u560_vserial_port_t *port)
{
    if (port == (u560_vserial_port_t *)0)
    {
        return (u560_vserial_ctrl_t *)0;
    }

    return (u560_vserial_ctrl_t *)port->ctrl_base;
}

static volatile uint8_t *prvGetTxBuf(u560_vserial_port_t *port)
{
    return (volatile uint8_t *)port->shm_base;
}

static volatile uint8_t *prvGetRxBuf(u560_vserial_port_t *port)
{
    return (volatile uint8_t *)(port->shm_base + port->buf_size);
}

static uint32_t prvTxRoom(u560_vserial_port_t *port, uint32_t *tx_write, uint32_t *tx_read)
{
    u560_vserial_ctrl_t *ctrl = prvGetCtrl(port);
    uint32_t mask = port->buf_size - 1u;
    uint32_t w = ctrl->tx_write & mask;
    uint32_t r = ctrl->tx_read & mask;

    if (tx_write != (uint32_t *)0)
    {
        *tx_write = w;
    }

    if (tx_read != (uint32_t *)0)
    {
        *tx_read = r;
    }

    return (r > w) ? (r - w - 1u) : (port->buf_size - w + r - 1u);
}

static uint32_t prvRxAvail(u560_vserial_port_t *port, uint32_t *rx_read, uint32_t *rx_write)
{
    u560_vserial_ctrl_t *ctrl = prvGetCtrl(port);
    uint32_t mask = port->buf_size - 1u;
    uint32_t r = ctrl->rx_read & mask;
    uint32_t w = ctrl->rx_write & mask;

    if (rx_read != (uint32_t *)0)
    {
        *rx_read = r;
    }

    if (rx_write != (uint32_t *)0)
    {
        *rx_write = w;
    }

    return (w >= r) ? (w - r) : (port->buf_size - r + w);
}

static BaseType_t prvRxIrqHandler(uint32_t pending_mask, void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    u560_vserial_port_t *port = (u560_vserial_port_t *)arg;
    u560_vserial_ctrl_t *ctrl = prvGetCtrl(port);
    int line_id;

    (void)pending_mask;

    if (port == (u560_vserial_port_t *)0)
    {
        return pdFALSE;
    }

    if (ctrl != (u560_vserial_ctrl_t *)0)
    {
        ctrl->frirq_cnt++;
    }

    port->local_rx_irqs++;

    if ((port->rx_sem != (SemaphoreHandle_t)0) &&
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        (void)xSemaphoreGiveFromISR(port->rx_sem, &xHigherPriorityTaskWoken);
    }

    line_id = (int)(port - &s_ports[0]);
    if ((line_id >= 0) &&
        (line_id < U560_VSERIAL_MAX_LINES) &&
        (port->rx_notify != (u560_vserial_rx_notify_t)0))
    {
        if (port->rx_notify(line_id, port->rx_notify_arg) != pdFALSE)
        {
            xHigherPriorityTaskWoken = pdTRUE;
        }
    }

    return xHigherPriorityTaskWoken;
}

static void prvM3a7SysIrqHandler(void)
{
    u560_vserial_port_t *port = &s_ports[U560_VSERIAL_LINE_SYS];
    uint32_t pending = *(volatile uint32_t *)(uintptr_t)U560_ICC_M3A7_TRIGGER_STA_ADDR;
    BaseType_t xHigherPriorityTaskWoken;

    pending &= port->rx_int_mask;
    if (pending == 0u)
    {
        return;
    }

    /* Leave other M3A7 sources pending for their owning interrupt handler. */
    *(volatile uint32_t *)(uintptr_t)U560_ICC_M3A7_TRIGGER_CLR_ADDR = pending;
    prvDataBarrier();

    xHigherPriorityTaskWoken = prvRxIrqHandler(pending, port);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

const char *u560_vserial_line_name(int line_id)
{
    u560_vserial_port_t *port = prvGetPort(line_id);

    if (port == (u560_vserial_port_t *)0)
    {
        return "unknown";
    }

    return port->name;
}

int u560_vserial_init_default(void)
{
    uint32_t i;
    int ret;

    ret = u560_cpcomm_init();
    if (ret != 0)
    {
        return ret;
    }

    for (i = 0u; i < U560_VSERIAL_MAX_LINES; i++)
    {
        u560_vserial_port_t *port = &s_ports[i];
        u560_vserial_ctrl_t *ctrl = prvGetCtrl(port);

        if (port->rx_sem == (SemaphoreHandle_t)0)
        {
            port->rx_sem = xSemaphoreCreateBinary();
        }

        if (port->io_lock == (SemaphoreHandle_t)0)
        {
            port->io_lock = xSemaphoreCreateMutex();
        }

        if ((port->rx_sem == (SemaphoreHandle_t)0) || (port->io_lock == (SemaphoreHandle_t)0))
        {
            return -1;
        }

        /* Diagonal reset on every (re)boot: drop own unconsumed commands and
         * skip stale peer data, so a dead previous session is never replayed.
         * Self-consistent even on random uninitialized TOPRAM (both cells end
         * up equal == empty ring), and undoes any stale fake-full state. */
        ctrl->tx_write = ctrl->tx_read; /* drop own unsent */
        ctrl->rx_read = ctrl->rx_write; /* skip stale responses */
        ctrl->magic = U560_VSERIAL_MAGIC;
        prvDataBarrier();

        if ((port->initialized == 0) && (i != U560_VSERIAL_LINE_SYS))
        {
            ret = u560_cpcomm_register_handler(port->rx_int_mask, prvRxIrqHandler, port);
            if (ret != 0)
            {
                return ret;
            }
        }

        port->initialized = 1;
    }

    if (s_m3a7_sys_irq_initialized == 0)
    {
        bsp_gic_register_handler(U560_M3A7_GIC_ID, prvM3a7SysIrqHandler);
        bsp_gic_enable(U560_M3A7_GIC_ID);
        s_m3a7_sys_irq_initialized = 1;
    }

    return 0;
}

int u560_vserial_lock(int line_id, uint32_t timeout_ms)
{
    u560_vserial_port_t *port = prvGetPort(line_id);

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0) || (port->io_lock == (SemaphoreHandle_t)0))
    {
        return -1;
    }

    if (xSemaphoreTake(port->io_lock, prvMsToTicks(timeout_ms)) != pdTRUE)
    {
        return -2;
    }

    return 0;
}

void u560_vserial_unlock(int line_id)
{
    u560_vserial_port_t *port = prvGetPort(line_id);

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0) || (port->io_lock == (SemaphoreHandle_t)0))
    {
        return;
    }

    (void)xSemaphoreGive(port->io_lock);
}

int u560_vserial_write(int line_id, const void *buf, size_t len, uint32_t timeout_ms)
{
    const uint8_t *in = (const uint8_t *)buf;
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;
    volatile uint8_t *tx_buf;
    TickType_t start_tick = xTaskGetTickCount();
    size_t written = 0u;
    int line_complete = 0;

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0) || (buf == (const void *)0))
    {
        return -1;
    }

    ctrl = prvGetCtrl(port);
    tx_buf = prvGetTxBuf(port);

    while (written < len)
    {
        uint32_t tx_write = 0u;
        uint32_t room;
        size_t chunk;
        size_t i;

        taskENTER_CRITICAL();
        room = prvTxRoom(port, &tx_write, (uint32_t *)0);
        if (room != 0u)
        {
            chunk = len - written;
            if (chunk > room)
            {
                chunk = room;
            }

            for (i = 0u; i < chunk; i++)
            {
                uint8_t ch = in[written++];

                tx_buf[tx_write] = ch;
                tx_write = (tx_write + 1u) & (port->buf_size - 1u);

                if (port->tx_mode != 0u && ch == '\n')
                {
                    line_complete = 1;
                }
            }

            ctrl->write_times++;
            prvDataBarrier();
            ctrl->tx_write = tx_write;
            port->local_tx_bytes += (uint32_t)chunk;
        }
        taskEXIT_CRITICAL();

        if (room != 0u)
        {
            continue;
        }

        if (timeout_ms == 0u)
        {
            break;
        }

        if (prvTimedOut(start_tick, timeout_ms) != 0)
        {
            port->write_timeouts++;
            break;
        }

        prvSleepOneTick();
    }

    if (written != 0u && ((port->tx_mode == 0u) || (line_complete != 0)))
    {
        ctrl->bkirq_cnt++;
        port->local_tx_irqs++;
        prvKickTx(port);
    }

    if ((written == 0u) && (len != 0u))
    {
        port->write_timeouts++;
    }

    return (int)written;
}

int u560_vserial_write_frame(int line_id, const void *buf, size_t len)
{
    const uint8_t *in = (const uint8_t *)buf;
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;
    volatile uint8_t *tx_buf;
    uint32_t tx_write;
    uint32_t room;
    size_t i;

    if ((port == (u560_vserial_port_t *)0) ||
        (port->initialized == 0) ||
        (buf == (const void *)0) ||
        (len == 0u) ||
        (len >= port->buf_size))
    {
        return -1;
    }

    ctrl = prvGetCtrl(port);
    tx_buf = prvGetTxBuf(port);

    taskENTER_CRITICAL();
    room = prvTxRoom(port, &tx_write, (uint32_t *)0);
    if (len > (size_t)room)
    {
        taskEXIT_CRITICAL();
        return -2;
    }

    for (i = 0u; i < len; i++)
    {
        tx_buf[tx_write] = in[i];
        tx_write = (tx_write + 1u) & (port->buf_size - 1u);
    }

    ctrl->write_times++;
    prvDataBarrier();
    ctrl->tx_write = tx_write;
    port->local_tx_bytes += (uint32_t)len;
    ctrl->bkirq_cnt++;
    port->local_tx_irqs++;
    taskEXIT_CRITICAL();

    prvKickTx(port);
    return 0;
}

void u560_vserial_kick_tx(int line_id)
{
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0))
    {
        return;
    }

    ctrl = prvGetCtrl(port);
    taskENTER_CRITICAL();
    ctrl->bkirq_cnt++;
    port->local_tx_irqs++;
    taskEXIT_CRITICAL();
    prvKickTx(port);
}

int u560_vserial_read(int line_id, void *buf, size_t len, uint32_t timeout_ms)
{
    uint8_t *out = (uint8_t *)buf;
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;
    volatile uint8_t *rx_buf;
    TickType_t start_tick = xTaskGetTickCount();
    size_t total = 0u;

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0) || (buf == (void *)0))
    {
        return -1;
    }

    ctrl = prvGetCtrl(port);
    rx_buf = prvGetRxBuf(port);

    for (;;)
    {
        uint32_t rx_read = 0u;
        uint32_t avail = 0u;
        size_t chunk;
        size_t i;

        taskENTER_CRITICAL();
        avail = prvRxAvail(port, &rx_read, (uint32_t *)0);
        if (avail != 0u)
        {
            chunk = len - total;
            if (chunk > avail)
            {
                chunk = avail;
            }

            for (i = 0u; i < chunk; i++)
            {
                out[total + i] = rx_buf[rx_read];
                rx_read = (rx_read + 1u) & (port->buf_size - 1u);
            }

            prvDataBarrier();
            ctrl->rx_read = rx_read;
            total += chunk;
            port->local_rx_bytes += (uint32_t)chunk;
        }
        taskEXIT_CRITICAL();

        if ((avail != 0u) || (total != 0u) || (len == 0u))
        {
            return (int)total;
        }

        if ((port->rx_sem == (SemaphoreHandle_t)0) ||
            (prvSchedulerRunning() == 0))
        {
            if (prvTimedOut(start_tick, timeout_ms) != 0)
            {
                if (timeout_ms != 0u) port->read_timeouts++;
                return 0;
            }

            prvSleepOneTick();
            continue;
        }

        {
            TickType_t wait_ticks = prvRemainingTicks(start_tick, timeout_ms);

            if (wait_ticks == 0u)
            {
                if (timeout_ms != 0u) port->read_timeouts++;
                return 0;
            }

            if (xSemaphoreTake(port->rx_sem, wait_ticks) != pdTRUE)
            {
                if (timeout_ms != 0u) port->read_timeouts++;
                return 0;
            }
        }
    }
}

void u560_vserial_flush_rx(int line_id)
{
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0))
    {
        return;
    }

    ctrl = prvGetCtrl(port);

    taskENTER_CRITICAL();
    ctrl->rx_read = ctrl->rx_write;
    prvDataBarrier();
    taskEXIT_CRITICAL();

    if (port->rx_sem != (SemaphoreHandle_t)0)
    {
        while (xSemaphoreTake(port->rx_sem, 0u) == pdTRUE)
        {
        }
    }
}

void u560_vserial_flush_tx(int line_id)
{
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0))
    {
        return;
    }

    ctrl = prvGetCtrl(port);

    /* Recovery for a stalled TX ring: discard everything the peer has not
     * consumed (tx_read is peer-owned and never touched). */
    taskENTER_CRITICAL();
    ctrl->tx_write = ctrl->tx_read;
    prvDataBarrier();
    taskEXIT_CRITICAL();
}

int u560_vserial_register_rx_notify(int line_id, u560_vserial_rx_notify_t notify, void *arg)
{
    u560_vserial_port_t *port = prvGetPort(line_id);

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0))
    {
        return -1;
    }

    taskENTER_CRITICAL();
    port->rx_notify = notify;
    port->rx_notify_arg = arg;
    taskEXIT_CRITICAL();
    return 0;
}

int u560_vserial_tap_seek_tail(int line_id, uint32_t *cursor)
{
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;

    if ((port == (u560_vserial_port_t *)0) || (port->initialized == 0) || (cursor == (uint32_t *)0))
    {
        return -1;
    }

    ctrl = prvGetCtrl(port);
    *cursor = ctrl->rx_write & (port->buf_size - 1u);
    return 0;
}

int u560_vserial_tap_read(int line_id, uint32_t *cursor, void *buf, size_t len)
{
    u560_vserial_port_t *port = prvGetPort(line_id);
    volatile uint8_t *rx_buf;
    uint32_t cur;
    uint32_t wr;
    uint32_t avail;
    size_t i;
    uint8_t *out = (uint8_t *)buf;

    if ((port == (u560_vserial_port_t *)0) ||
        (port->initialized == 0) ||
        (cursor == (uint32_t *)0) ||
        (buf == (void *)0))
    {
        return -1;
    }

    rx_buf = prvGetRxBuf(port);
    cur = (*cursor) & (port->buf_size - 1u);
    wr = prvGetCtrl(port)->rx_write & (port->buf_size - 1u);
    avail = (wr >= cur) ? (wr - cur) : (port->buf_size - cur + wr);
    if (avail == 0u)
    {
        return 0;
    }
    if (len > (size_t)avail)
    {
        len = (size_t)avail;
    }

    for (i = 0u; i < len; i++)
    {
        out[i] = rx_buf[cur];
        cur = (cur + 1u) & (port->buf_size - 1u);
    }
    *cursor = cur;
    return (int)len;
}

int u560_vserial_get_diag(int line_id, u560_vserial_diag_t *diag)
{
    u560_vserial_port_t *port = prvGetPort(line_id);
    u560_vserial_ctrl_t *ctrl;

    if ((port == (u560_vserial_port_t *)0) || (diag == (u560_vserial_diag_t *)0))
    {
        return -1;
    }

    ctrl = prvGetCtrl(port);

    diag->ctrl_base = port->ctrl_base;
    diag->shm_base = port->shm_base;
    diag->shm_size = port->shm_size;
    diag->buf_size = port->buf_size;
    diag->rx_int_mask = port->rx_int_mask;
    diag->tx_int_mask = port->tx_int_mask;
    diag->tx_write = ctrl->tx_write;
    diag->tx_read = ctrl->tx_read;
    diag->rx_write = ctrl->rx_write;
    diag->rx_read = ctrl->rx_read;
    diag->ctrl_magic = ctrl->magic;
    diag->ctrl_frirq_cnt = ctrl->frirq_cnt;
    diag->ctrl_write_times = ctrl->write_times;
    diag->ctrl_bkirq_cnt = ctrl->bkirq_cnt;
    diag->local_rx_irqs = port->local_rx_irqs;
    diag->local_tx_irqs = port->local_tx_irqs;
    diag->local_rx_bytes = port->local_rx_bytes;
    diag->local_tx_bytes = port->local_tx_bytes;
    diag->read_timeouts = port->read_timeouts;
    diag->write_timeouts = port->write_timeouts;
    diag->rx_pending = prvRxAvail(port, (uint32_t *)0, (uint32_t *)0);
    diag->tx_room = prvTxRoom(port, (uint32_t *)0, (uint32_t *)0);
    diag->tx_mode = port->tx_mode;
    diag->initialized = port->initialized;
    return 0;
}
