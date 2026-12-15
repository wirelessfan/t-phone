/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_amp_ctrl.c
Description : AMP control messages and shared buffers.
History:
***************************************************************************/

#include <string.h>
#include "virtio_amp_ctrl.h"
#include "virtio_amp.h"
#include "virtio_debug.h"
#include "basic_io.h"
#include "nand_lfs_port.h"
#include "spi_nor_flash.h"
#include "u560_cpcomm.h"
#include "uni_netbuf_cp_ext.h"

#define amp_wmb()   __DSB()
#define amp_rmb()   __DSB()

static inline uint32_t amp_mmio_read32(volatile uint32_t *addr)
{
    uint32_t val = *addr;
    amp_rmb();
    return val;
}

static inline uint32_t min_u32(uint32_t a, uint32_t b) { return (a < b) ? a : b; }
static inline size_t min_sz(size_t a, size_t b) { return (a < b) ? a : b; }

#define AMP_LOG_PS  0
#define AMP_LOG_PHY 1

static struct amp_ctrl_dev *g_amp_dev;

int amp_ctrl_get_mainbuf_region(amp_mainbuf_region_t *region)
{
    struct amp_share *shared = g_amp_dev->amp_share;
    if (shared->mainbuf_magic != AMP_MAINBUF_MAGIC_V1) return 0;
    __DMB();
    region->addr = shared->mainbuf_region.addr;
    region->size = shared->mainbuf_region.size;
    return 1;
}

static void amp_ctrl_try_mainbuf_region(void)
{
#if U560_CP_MAINBUF_EXT_SUPPORTED
    amp_mainbuf_region_t region;
    /* Startup notification covers an early CP publication; subsequent
     * publications arrive through the existing CP doorbell. */
    if (amp_ctrl_get_mainbuf_region(&region))
        (void)uni_netbuf_extend_main_from_cp(region.addr, region.size);
#endif
}

static void amp_ctrl_sanitize_async_indices(struct amp_ctrl_dev *amp)
{
    if ((amp == NULL) || (amp->amp_share == NULL)) {
        return;
    }

    if ((amp->amp_share->r8_to_a7_async_write >= ASYNC_MSG_QUEUE_SIZE) ||
        (amp->amp_share->r8_to_a7_async_read >= ASYNC_MSG_QUEUE_SIZE)) {
        amp->amp_share->r8_to_a7_async_write = 0u;
        amp->amp_share->r8_to_a7_async_read = 0u;
    }

    amp_wmb();
}


static amp_event_callback_t g_event_callback;
static void *g_event_callback_ctx;
static amp_apdiag_callback_t g_apdiag_callback;
static void *g_apdiag_callback_ctx;
static amp_voice_callback_t g_voice_callback;
static void *g_voice_callback_ctx;

void amp_ctrl_register_event_callback(amp_event_callback_t cb, void *ctx)
{
    g_event_callback = cb;
    g_event_callback_ctx = ctx;
}

void amp_ctrl_register_apdiag_callback(amp_apdiag_callback_t cb, void *ctx)
{
    g_apdiag_callback = cb;
    g_apdiag_callback_ctx = ctx;
}

void amp_ctrl_register_voice_callback(amp_voice_callback_t cb, void *ctx)
{
    g_voice_callback = cb;
    g_voice_callback_ctx = ctx;
}

static void amp_notify_user_event(struct amp_ctrl_dev *amp, uint32_t cmd, uint32_t core_id)
{
    struct amp_ctrl_msg msg = {0};

    (void)amp;
    msg.cmd = cmd;
    msg.core_id = core_id;

    if (g_event_callback) {
        g_event_callback(&msg, NULL, 0, g_event_callback_ctx);
    }
}

static void amp_notify_user_log_ready(struct amp_ctrl_dev *amp, uint32_t core_id)
{
    amp_notify_user_event(amp, AMP_CTRL_CMD_LOG_OP, core_id);
}

#define AMP_ASSERT_LOG_MAX_BLOCKS   4
#define AMP_ASSERT_LOG_MAX_SIZE     (AMP_ASSERT_LOG_MAX_BLOCKS * AMP_LOG_BLOCK_SIZE)

static void amp_notify_user_assert_log(struct amp_ctrl_dev *amp, uint32_t core_id,
                                       uint32_t write_idx, uint32_t read_idx)
{
    struct amp_ctrl_msg msg = {0};
    uint8_t *log_base;
    uint32_t blk_count, buf_size;
    uint8_t *data_buf = NULL;
    uint32_t buf_offset;
    size_t first_part;

    msg.cmd = AMP_CTRL_CMD_ASSERT_LOG;
    msg.core_id = core_id;

    log_base = (core_id == CORE_PS) ? amp->log_virt_base_ps : amp->log_virt_base_phy;

    if (write_idx >= read_idx)
        blk_count = write_idx - read_idx;
    else
        blk_count = AMP_LOG_BLOCK_COUNT - read_idx + write_idx;

    if (blk_count > AMP_ASSERT_LOG_MAX_BLOCKS) {
        read_idx = (write_idx + AMP_LOG_BLOCK_COUNT - AMP_ASSERT_LOG_MAX_BLOCKS)
                   % AMP_LOG_BLOCK_COUNT;
        blk_count = AMP_ASSERT_LOG_MAX_BLOCKS;
    }

    if (blk_count == 0 || !log_base) {
        io_printf("amp_assert_log: core=%u no data (blk_count=%u)\n", core_id, blk_count);
        if (g_event_callback) {
            g_event_callback(&msg, NULL, 0, g_event_callback_ctx);
        }
        return;
    }

    buf_size = blk_count * AMP_LOG_BLOCK_SIZE;
    data_buf = pvPortMalloc(buf_size);
    if (!data_buf) {
        io_printf("amp_assert_log: pvPortMalloc %u failed\n", buf_size);
        if (g_event_callback) {
            g_event_callback(&msg, NULL, 0, g_event_callback_ctx);
        }
        return;
    }

    buf_offset = (read_idx % AMP_LOG_BLOCK_COUNT) * AMP_LOG_BLOCK_SIZE;
    first_part = min_sz((size_t)buf_size,
                        (size_t)(AMP_LOG_BLOCK_COUNT - (read_idx % AMP_LOG_BLOCK_COUNT))
                        * AMP_LOG_BLOCK_SIZE);
    memcpy(data_buf, log_base + buf_offset, first_part);
    if (buf_size > first_part)
        memcpy(data_buf + first_part, log_base, buf_size - first_part);

    msg.log.size = buf_size;
    io_printf("amp_assert_log: core=%u blk=%u size=%u bytes\n", core_id, blk_count, buf_size);
    if (g_event_callback) {
        g_event_callback(&msg, data_buf, buf_size, g_event_callback_ctx);
    }
    vPortFree(data_buf);
}

static inline uint32_t amp_get_log_op_type(const struct amp_ctrl_msg *evt)
{
//     io_printf("amp_get_log_op_type log_id:%d\n", evt->log.log_id);
    if (evt->log.log_id == AMP_LOG_PS)
        return evt->log.op_type;
    else if (evt->log.log_id == AMP_LOG_PHY)
        return evt->log.op_type;
    else
        return LOG_OP_READ_NONE;
}

int amp_ctrl_send_cmd_sync(uint32_t cmd, struct amp_ctrl_msg msg, int timeout_ms)
{
    struct amp_ctrl_dev *amp = g_amp_dev;
    int ret;
    BaseType_t taken;

    if (!amp || !amp->amp_share)
        return -pdFREERTOS_ERRNO_ENODEV;

    taken = xSemaphoreTake(amp->lock, pdMS_TO_TICKS(timeout_ms));
    if (taken != pdTRUE)
        return -pdFREERTOS_ERRNO_EBUSY;

    if (amp->amp_share->a7_to_r8_sync_busy != 0) {
        xSemaphoreGive(amp->lock);
        io_printf("[AMP] Sync channel busy, command 0x%x deferred\n", cmd);
        return -pdFREERTOS_ERRNO_EBUSY;
    }

    xSemaphoreTake(amp->cmd_semaphore, 0);
    amp->amp_share->a7_to_r8_sync_busy = 1;
    memcpy(amp->a7_to_r8_sync_req, &msg, sizeof(msg));

    amp_wmb();
    xSemaphoreGive(amp->lock);

    virtio_amp_notify_ap2cp((uintptr_t)amp->frnt_int_base,
                            AMP_INT_AP2CP_SET_OFFSET,
                            AMP_INT_A72R8_EVENT);

    if (xSemaphoreTake(amp->cmd_semaphore, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        io_printf("[AMP] Command 0x%x timeout\n", cmd);

        xSemaphoreTake(amp->lock, portMAX_DELAY);
        amp->amp_share->a7_to_r8_sync_busy = 0;
        xSemaphoreGive(amp->lock);

        return -pdFREERTOS_ERRNO_ETIMEDOUT;
    }

    xSemaphoreTake(amp->lock, portMAX_DELAY);
    ret = amp->a7_to_r8_sync_resp->cmd_result;
    amp->amp_share->a7_to_r8_sync_busy = 0;
    xSemaphoreGive(amp->lock);

    return ret;
}

int amp_ctrl_send_a7_async_msg(const struct amp_ctrl_msg *msg)
{
    struct amp_ctrl_dev *amp = g_amp_dev;
    uint32_t write_idx;
    uint32_t read_idx;
    uint32_t next_write;

    if ((amp == NULL) || (amp->amp_share == NULL) ||
        (amp->a7_to_r8_async_queue == NULL) || (msg == NULL)) {
        return -pdFREERTOS_ERRNO_ENODEV;
    }

    /* The async ring survives CP sleep for APDiag/Voice only. Do not reintroduce
     * the old wake command on this path. */
    if ((msg->cmd == AMP_CTRL_CMD_VOICE) && (msg->evt_type == EVT_MSG)) {
        /* Voice ring doorbell allowed on A7->R8 async lane. */
    } else if ((msg->cmd != AMP_CTRL_CMD_APDIAG) ||
               (msg->core_id != AMP_APDIAG_BODY_REF) ||
               (msg->evt_type != AMP_APDIAG_EVT_REQ)) {
        return -pdFREERTOS_ERRNO_EINVAL;
    }

    if (xSemaphoreTake(amp->lock, 0) != pdTRUE) {
        return -pdFREERTOS_ERRNO_EBUSY;
    }

    write_idx = amp->amp_share->a7_to_r8_async_write;
    read_idx = amp->amp_share->a7_to_r8_async_read;
    if ((write_idx >= ASYNC_MSG_QUEUE_SIZE) ||
        (read_idx >= ASYNC_MSG_QUEUE_SIZE)) {
        xSemaphoreGive(amp->lock);
        return -pdFREERTOS_ERRNO_EIO;
    }

    next_write = (write_idx + 1U) % ASYNC_MSG_QUEUE_SIZE;
    if (next_write == read_idx) {
        xSemaphoreGive(amp->lock);
        return -pdFREERTOS_ERRNO_ENOSPC;
    }

    memcpy(&amp->a7_to_r8_async_queue->msgs[write_idx], msg, sizeof(*msg));
    amp_wmb();
    amp->amp_share->a7_to_r8_async_write = next_write;
    amp_wmb();
    xSemaphoreGive(amp->lock);

    /* This invokes the CM3 wake hook before the AP->CP doorbell is written. */
    virtio_amp_notify_ap2cp((uintptr_t)amp->frnt_int_base,
                            AMP_INT_AP2CP_SET_OFFSET,
                            AMP_INT_A72R8_EVENT);
    return 0;
}

static flash_ops_t g_flash_ops;

#if defined(U560_LFS_STORAGE_NOR) && (U560_LFS_STORAGE_NOR == 1)
extern NORFLASH_DEF_PTR norflash_default;
#define AMP_CTRL_FLASH_DEV norflash_default
#else
#define AMP_CTRL_FLASH_DEV ((NORFLASH_DEF_PTR)0)
#endif

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
static int amp_nor_read(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, void *data)
{
    int ret;

    (void)dev;
    ret = nor_lfs_quad_dma_read(address, data, size);
    return (ret == (int)size) ? 0 : ((ret < 0) ? ret : -pdFREERTOS_ERRNO_EIO);
}

static int amp_nor_write(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, const void *data)
{
    int ret;

    (void)dev;
    ret = nor_lfs_quad_dma_write(address, data, size);
    return (ret == (int)size) ? 0 : ((ret < 0) ? ret : -pdFREERTOS_ERRNO_EIO);
}

static int amp_nor_erase(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size)
{
    int ret;

    if (nor_lfs_flash_lock() != 0) {
        return -pdFREERTOS_ERRNO_EBUSY;
    }

    ret = norflash_erase(dev, address, size);
    nor_lfs_flash_unlock();
    return (ret < 0) ? ret : 0;
}

static void amp_ctrl_register_default_nor_ops(struct amp_ctrl_dev *amp)
{
    flash_ops_t ops;

    ops.read = amp_nor_read;
    ops.write = amp_nor_write;
    ops.erase = amp_nor_erase;
    ops.erase_size = FLASH_SECTOR_SIZE;
    ops.total_size = amp->nvm_size;
    amp_ctrl_register_flash_ops(&ops);
}
#endif

void amp_ctrl_register_flash_ops(const flash_ops_t *ops)
{
    if (ops) {
        g_flash_ops = *ops;
    }
}

void amp_ctrl_set_log_buffers(uint8_t *ps_base, uint8_t *phy_base)
{
    struct amp_ctrl_dev *amp = g_amp_dev;

    if (amp == NULL)
    {
        return;
    }

    amp->log_virt_base_ps  = ps_base;
    amp->log_virt_base_phy = phy_base;
}

static int amp_flash_op(struct amp_ctrl_dev *amp, struct amp_ctrl_msg *evt)
{
    uint32_t flash_addr;
    uint32_t ddr_phys;
    size_t size;
    uint32_t op;
    uint8_t *ddr_virt = NULL;
    int ret = 0;

    if (!evt)
        return -pdFREERTOS_ERRNO_EINVAL;

    flash_addr = evt->flash.flash_addr;
    ddr_phys  = evt->flash.mem_addr;
    size      = evt->flash.size;
    op        = evt->flash.op_type;

    if (size == 0) {
        io_printf("[AMP] Invalid FLASH size: 0\n");
        return -pdFREERTOS_ERRNO_EINVAL;
    }

    if (flash_addr < amp->nvm_offset ||
        flash_addr >= amp->nvm_offset + amp->nvm_size ||
        size > amp->nvm_offset + amp->nvm_size - flash_addr) {
        io_printf("[AMP] FLASH access out of NV region [0x%08x, +0x%zx)\n",
                  flash_addr, size);
        return -pdFREERTOS_ERRNO_EACCES;
    }

    if (op != FLASH_OP_ERASE) {
        if (!ddr_phys) {
            io_printf("[AMP] Invalid memory address for non-erase op\n");
            return -pdFREERTOS_ERRNO_EINVAL;
        }

        ddr_virt = (uint8_t *)ddr_phys;
    }

    switch (op) {
    case FLASH_OP_READ:
        if (!g_flash_ops.read) {
            ret = -pdFREERTOS_ERRNO_EOPNOTSUPP;
            break;
        }
        ret = g_flash_ops.read(AMP_CTRL_FLASH_DEV, flash_addr, (uint32_t)size, ddr_virt);
        if (ret) {
            io_printf("[AMP] FLASH read failed at 0x%x: %d\n", flash_addr, ret);
        }
        break;

    case FLASH_OP_WRITE:
        if (!g_flash_ops.write) {
            ret = -pdFREERTOS_ERRNO_EOPNOTSUPP;
            break;
        }

        ret = g_flash_ops.write(AMP_CTRL_FLASH_DEV, flash_addr, (uint32_t)size, ddr_virt);
        if (ret) {
            io_printf("[AMP] FLASH write failed at 0x%x: %d\n", flash_addr, ret);
            break;
        }

        break;

    case FLASH_OP_ERASE:
        if (!g_flash_ops.erase) {
            ret = -pdFREERTOS_ERRNO_EOPNOTSUPP;
            break;
        }
        ret = g_flash_ops.erase(AMP_CTRL_FLASH_DEV, flash_addr, (uint32_t)size);
        if (ret) {
            io_printf("[AMP] FLASH erase failed at 0x%x: %d\n", flash_addr, ret);
        }
        break;

    default:
        io_printf("[AMP] Unknown FLASH op: %u\n", op);
        ret = -pdFREERTOS_ERRNO_EINVAL;
        break;
    }

    return ret;
}

int amp_ctrl_handle_cmd(struct amp_ctrl_msg *msg)
{
    struct amp_ctrl_dev *amp = g_amp_dev;
    int ret;

    if (!amp) {
        io_printf("[AMP] Device not ready\n");
        return -pdFREERTOS_ERRNO_ENODEV;
    }

    if (!msg) {
        return -pdFREERTOS_ERRNO_EINVAL;
    }

    io_printf("[AMP] handle_cmd: cmd=%u\n", msg->cmd);

    switch (msg->cmd) {
    case AMP_CMD_TEST:
        io_printf("[AMP] Received AMP_CMD_TEST\n");
        ret = amp_ctrl_send_cmd_sync(msg->cmd, *msg, 2000);
        msg->cmd_result = (amp_result)ret;
        if (g_event_callback) {
            g_event_callback(msg, NULL, 0, g_event_callback_ctx);
        }
        break;

    case AMP_CTRL_CMD_LOG_OP:
        io_printf("[AMP] Received LOG_OP command\n");
        ret = amp_ctrl_send_cmd_sync(msg->cmd, *msg, 2000);
        msg->cmd_result = (amp_result)ret;
        if (g_event_callback) {
            g_event_callback(msg, NULL, 0, g_event_callback_ctx);
        }
        break;

    case AMP_CTRL_CMD_FLASH_OP:
        io_printf("[AMP] Received FLASH_OP command\n");
        ret = amp_ctrl_send_cmd_sync(msg->cmd, *msg, 2000);
        if (ret == 0) {
            ret = amp_flash_op(amp, msg);
        }
        msg->cmd_result = (amp_result)ret;
        if (g_event_callback) {
            g_event_callback(msg, NULL, 0, g_event_callback_ctx);
        }
        break;

    default:
        io_printf("[AMP] Unsupported command: 0x%x\n", msg->cmd);
        msg->cmd_result = (amp_result)(-pdFREERTOS_ERRNO_EINVAL);
        if (g_event_callback) {
            g_event_callback(msg, NULL, 0, g_event_callback_ctx);
        }
        ret = -pdFREERTOS_ERRNO_EINVAL;
        break;
    }

    return ret;
}

static BaseType_t amp_ctrl_cpcomm_isr(uint32_t pending_mask, void *arg)
{
    struct amp_ctrl_dev *amp = g_amp_dev;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    (void)pending_mask;
    (void)arg;

    if (!amp)
        return pdFALSE;

    if (amp->amp_share->a7_to_r8_sync_busy == 0) {
        xSemaphoreGiveFromISR(amp->cmd_semaphore, &xHigherPriorityTaskWoken);
    }

    if (amp->amp_share->r8_to_a7_sync_busy != 0) {
        if (amp->event_work != NULL) {
            vTaskNotifyGiveFromISR(amp->event_work, &xHigherPriorityTaskWoken);
        }
    }

    {
        int drain_count = 0;
        amp_ctrl_sanitize_async_indices(amp);
        while (amp->amp_share->r8_to_a7_async_read != amp->amp_share->r8_to_a7_async_write
               && drain_count < ASYNC_MSG_QUEUE_SIZE) {
            uint32_t r_idx = amp->amp_share->r8_to_a7_async_read;
            struct amp_ctrl_msg evt;

            memcpy(&evt, &amp->r8_to_a7_async_queue->msgs[r_idx], sizeof(evt));
            amp->amp_share->r8_to_a7_async_read = (r_idx + 1) % ASYNC_MSG_QUEUE_SIZE;
            drain_count++;

            {
                bool pushed;
                bool is_high_prio = (evt.cmd == AMP_CTRL_CMD_FLASH_OP) ||
                                    (evt.cmd == AMP_CTRL_CMD_APDIAG) ||
                                    (evt.cmd == AMP_CTRL_CMD_VOICE);
                pushed = amp_event_fifo_push(amp, &evt, is_high_prio);
                if (!pushed && is_high_prio) {
                    io_printf("[AMP] CRITICAL: High-priority async event (cmd=%u) dropped during drain!\n", evt.cmd);
                }
            }
        }

        if (amp->event_work != NULL) {
            vTaskNotifyGiveFromISR(amp->event_work, &xHigherPriorityTaskWoken);
        }
    }

    return xHigherPriorityTaskWoken;
}

static void u560_amp_ctrl_task(void *arg)
{
    struct amp_ctrl_dev *amp = g_amp_dev;
    struct amp_ctrl_msg evt;
    bool has_event;

    (void)arg;

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        amp_ctrl_try_mainbuf_region();

        xSemaphoreTake(amp->lock, portMAX_DELAY);
        if (amp->amp_share->r8_to_a7_sync_busy == 1) {
            memcpy(&evt, amp->r8_to_a7_sync_req, sizeof(evt));
            xSemaphoreGive(amp->lock);

            amp_flash_op(amp, &evt);

            amp->r8_to_a7_sync_resp->flash.op_type = FLASH_OP_DONE;
            amp_wmb();
            amp->amp_share->r8_to_a7_sync_busy = 0;
        } else {
            xSemaphoreGive(amp->lock);
        }

        do {
            has_event = false;

            xSemaphoreTake(amp->lock, portMAX_DELAY);
            if (amp_event_fifo_pop(amp, &evt)) {
                has_event = true;
            }
            xSemaphoreGive(amp->lock);

            if (!has_event)
                break;

            switch (evt.cmd) {
            case AMP_CTRL_CMD_FLASH_OP:
                io_printf("[AMP] Processing async FLASH event\n");
                amp_flash_op(amp, &evt);
                break;
            case AMP_CTRL_CMD_LOG_OP:
                amp_notify_user_log_ready(amp, evt.core_id);
                break;
            case AMP_CTRL_CMD_ASSERT_LOG: {
                uint32_t read_idx  = (evt.core_id == CORE_PS)
                                ? amp->amp_share->log_read_idx_ps
                                : amp->amp_share->log_read_idx_phy;
                uint32_t write_idx = (evt.core_id == CORE_PS)
                                ? amp->amp_share->log_write_idx_ps
                                : amp->amp_share->log_write_idx_phy;
                io_printf("[AMP] Assert lastlog event, core=%u write=%u read=%u\n",
                       evt.core_id, write_idx, read_idx);
                amp_notify_user_assert_log(amp, evt.core_id, write_idx, read_idx);
                break;
            }
            case AMP_CTRL_CMD_APDIAG:
                if (g_apdiag_callback != NULL) {
                    g_apdiag_callback(&evt, g_apdiag_callback_ctx);
                }
                break;
            case AMP_CTRL_CMD_VOICE:
                if (g_voice_callback != NULL) {
                    g_voice_callback(&evt, g_voice_callback_ctx);
                }
                break;
            default:
                io_printf("[AMP] Unknown async event cmd: %u\n", evt.cmd);
                break;
            }

        } while (true);

        xSemaphoreTake(amp->lock, portMAX_DELAY);
        if (!amp_event_fifo_empty(amp)) {
            xSemaphoreGive(amp->lock);
            xTaskNotifyGive(amp->event_work);
        } else {
            xSemaphoreGive(amp->lock);
        }
    }
}

int amp_ctrl_init(void)
{
    struct amp_ctrl_dev *amp;
    int ret;

    if (g_amp_dev != NULL) {
        io_printf("[AMP] Already initialized\n");
        return -pdFREERTOS_ERRNO_EBUSY;
    }

    amp = pvPortMalloc(sizeof(*amp));
    if (!amp)
        return -pdFREERTOS_ERRNO_ENOMEM;
    memset(amp, 0, sizeof(*amp));

    amp->lock = xSemaphoreCreateMutex();
    if (amp->lock == NULL) {
        vPortFree(amp);
        return -pdFREERTOS_ERRNO_ENOMEM;
    }

    amp->cmd_semaphore = xSemaphoreCreateBinary();
    if (amp->cmd_semaphore == NULL) {
        vSemaphoreDelete(amp->lock);
        vPortFree(amp);
        return -pdFREERTOS_ERRNO_ENOMEM;
    }

    amp->shared_base = (uint8_t *)U560_AMP_CTRL_BASE;

    amp->amp_share             = (struct amp_share *)(amp->shared_base + OFFSET_AMP_SHARE);
    amp->a7_to_r8_sync_req     = (struct amp_ctrl_msg *)(amp->shared_base + OFFSET_A7_TO_R8_SYNC_REQ);
    amp->a7_to_r8_sync_resp    = (struct amp_ctrl_msg *)(amp->shared_base + OFFSET_A7_TO_R8_SYNC_RESP);
    amp->a7_to_r8_async_queue  = (struct amp_async_queue *)(amp->shared_base + OFFSET_A7_TO_R8_ASYNC_QUEUE);
    amp->r8_to_a7_sync_req     = (struct amp_ctrl_msg *)(amp->shared_base + OFFSET_R8_TO_A7_SYNC_REQ);
    amp->r8_to_a7_sync_resp    = (struct amp_ctrl_msg *)(amp->shared_base + OFFSET_R8_TO_A7_SYNC_RESP);
    amp->r8_to_a7_async_queue  = (struct amp_async_queue *)(amp->shared_base + OFFSET_R8_TO_A7_ASYNC_QUEUE);

    /* A7 owns the producer state for the A7 -> R8 channels.  Clear both
     * async indices on every AP boot so stale shared SRAM cannot make the
     * first APDiag request look queued or make the ring appear full. */
    amp->amp_share->a7_to_r8_sync_busy   = 0;
    amp->amp_share->a7_to_r8_async_write = 0;
    amp->amp_share->a7_to_r8_async_read  = 0;

    amp->amp_share->r8_to_a7_sync_busy   = 0;
    amp->amp_share->r8_to_a7_async_write = 0;
    amp->amp_share->r8_to_a7_async_read  = 0;

    if (amp->r8_to_a7_async_queue != NULL) {
        memset(amp->r8_to_a7_async_queue, 0, sizeof(*amp->r8_to_a7_async_queue));
    }

    amp_wmb();

    amp->frnt_int_base = (uint8_t *)U560_VIRTIO_AMP_AP2CP_INT_BASE;
    amp->end_int_base  = (uint8_t *)U560_VIRTIO_AMP_CP2AP_INT_BASE;

    amp->nvm_offset = 0x10000;
    amp->nvm_size   = 0xe0000;

#if defined(U560_LFS_STORAGE_NOR) && (U560_LFS_STORAGE_NOR == 1)
    amp_ctrl_register_default_nor_ops(amp);
#endif

    amp->log_virt_base_ps  = NULL;
    amp->log_virt_base_phy = NULL;
    amp->log_total_ps_size  = 0;
    amp->log_total_phy_size = 0;

    ret = u560_cpcomm_init();
    if (ret != 0)
    {
        return ret;
    }

    g_amp_dev = amp;

    {
        ret = u560_cpcomm_register_handler(AMP_INT_EVENT_CP2AP_PS,
                                               amp_ctrl_cpcomm_isr, NULL);
        if (ret != 0) {
            io_printf("[AMP] cpcomm register handler failed (%d)\n", ret);
            vSemaphoreDelete(amp->cmd_semaphore);
            vSemaphoreDelete(amp->lock);
            vPortFree(amp);
            g_amp_dev = NULL;
            return -pdFREERTOS_ERRNO_ENODEV;
        }
    }

    if (xTaskCreate(u560_amp_ctrl_task,
                    "amp_ctrl",
                    U560_AMP_CTRL_INIT_TASK_STACK,
                    NULL,
                    U560_AMP_CTRL_INIT_TASK_PRIO,
                    &amp->event_work) != pdPASS)
    {
        io_printf("[AMP] Failed to create amp_ctrl task\n");
        vSemaphoreDelete(amp->cmd_semaphore);
        vSemaphoreDelete(amp->lock);
        vPortFree(amp);
        g_amp_dev = NULL;
        return -pdFREERTOS_ERRNO_ENOMEM;
    }

#if U560_CP_MAINBUF_EXT_SUPPORTED
    /* Inspect persistent publication after event_work is assigned, including
     * a doorbell delivered before task creation. MAIN is initialized first. */
    xTaskNotifyGive(amp->event_work);
#endif
    io_printf("[AMP] Initialized successfully\n");
    return 0;
}

int amp_ctrl_deinit(void)
{
    struct amp_ctrl_dev *amp = g_amp_dev;

    if (!amp)
        return 0;

    if (amp->event_work != NULL) {
        vTaskDelete(amp->event_work);
        amp->event_work = NULL;
    }

    if (amp->cmd_semaphore != NULL) {
        vSemaphoreDelete(amp->cmd_semaphore);
        amp->cmd_semaphore = NULL;
    }
    if (amp->lock != NULL) {
        vSemaphoreDelete(amp->lock);
        amp->lock = NULL;
    }

    vPortFree(amp);
    g_amp_dev = NULL;

    io_printf("[AMP] Deinitialized\n");
    return 0;
}
