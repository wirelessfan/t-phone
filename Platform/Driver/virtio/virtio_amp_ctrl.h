/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_amp_ctrl.h
Description : AMP control messages and shared buffers.
History:
***************************************************************************/

#ifndef _AMP_CTRL_H_
#define _AMP_CTRL_H_

#include "u560_addr.h"
#include "amp_mainbuf_abi.h"
#include "stdbool.h"
#include "string.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "portmacro.h"
#include "spi_nor_flash.h"

#define AMP_CTRL_NAME           "amp_ctrl"
#define LOG_BUFFER_PAGE_SIZE    8192
/* CP→AP (R8→A7): interrupt bits */
#define AMP_INT_EVENT_CP2AP_PS  0x2000
/* AP→CP (A7→R8): interrupt bits */
#define AMP_INT_A72R8_EVENT     0x4000
#define INT_DIR_CP2AP           0
#define INT_DIR_AP2CP           1
#define AMP_INT_STATUS          0
#define AMP_INT_SET             1
#define AMP_INT_CLEAR           2
/*
 * U560_CPCOMM_AP2CP_SET_REG is already the hardware SET register, unlike
 * the generic IPC base assumed by AMP_INT_SET above.  AMP control therefore
 * uses a zero relative offset when ringing its A7 -> R8 doorbell.
 */
#define AMP_INT_AP2CP_SET_OFFSET 0
#define AMP_EVENT_FIFO_DEPTH    16
#define AMP_CMD_TEST            0xFF
#define AMP_HIGH_PRIO_RESERVED_SLOTS 6
#define AMP_APDIAG_BODY_INLINE  0U
#define AMP_APDIAG_BODY_REF     1U
#define AMP_APDIAG_EVT_REQ      1U
#define AMP_APDIAG_EVT_RESP     2U

struct log_buffer_slot {
    void *virt_addr;
    bool in_use;
    size_t size;
};

typedef enum {
    AMP_CTRL_CMD_NONE = 0,
    AMP_CTRL_CMD_FLASH_OP,
    AMP_CTRL_CMD_LOG_OP,
    AMP_CTRL_CMD_ASSERT_LOG,
    AMP_CTRL_CMD_TEST,
    /* A7<->R8 APDiag bridge only; never use this async lane for wake. */
    AMP_CTRL_CMD_APDIAG,
    /* 6..9 reserved for RTK_DATA/RTK_CTRL/LAE_DATA/LAE_CTRL on CP master. */
    AMP_CTRL_CMD_VOICE = 10,
    AMP_CTRL_CMD_MAX,
} amp_ctrl_cmd;

typedef enum {
    AMP_CTRL_CMD_NONE_FIN = 0,
    AMP_CTRL_CMD_FLASH_OP_FIN,
    AMP_CTRL_CMD_LOG_OP_FIN,
    AMP_CTRL_CMD_TEST_FIN,
    AMP_CTRL_CMD_MAX_FIN,
} amp_ctrl_cmd_fin;

typedef enum {
    FLASH_OP_READ_NONE = 0,
    FLASH_OP_READ,
    FLASH_OP_WRITE,
    FLASH_OP_ERASE,
    FLASH_OP_DONE,
} flash_op_type;

typedef enum {
    LOG_OP_READ_NONE = 0,
    LOG_OP_READ,
    LOG_OP_WRITE,
    LOG_OP_ERASE,
    LOG_OP_DONE,
} log_op_type;

typedef enum {
    AMP_CMD_FIN = 0,
    AMP_CMD_RUN,
} amp_result;

typedef enum {
    LOG_UNREADY = 0,
    LOG_READY,
} log_status;

typedef enum {
    EVT_REQ,
    EVT_RESP,
    EVT_MSG,
} evt_type;

typedef enum {
    CORE_PS,
    CORE_PHY,
} core_id;

#define U560_AMP_CTRL_INIT_TASK_STACK      6144U
#define U560_AMP_CTRL_INIT_TASK_PRIO       (configMAX_PRIORITIES - 1)
#define U560_AMP_CTRL_BKREADY_TIMEOUT_MS   100U

#define AMP_LOG_BLOCK_SIZE      8192
#define NUM_LOG_BLOCKS          16
#define AMP_LOG_BLOCK_COUNT     64   /* 512KB / 8KB */
#define HEADER_OFFSET           0
#define LOG_DATA_OFFSET         64
#define AMP_LOG_TOTAL_SIZE      (AMP_LOG_BLOCK_SIZE * AMP_LOG_BLOCK_COUNT) // 0x80000

#define OFFSET_AMP_SHARE            0x000
#define OFFSET_A7_TO_R8_SYNC_REQ    0x080
#define OFFSET_A7_TO_R8_SYNC_RESP   0x100
#define OFFSET_A7_TO_R8_ASYNC_QUEUE 0x180
#define OFFSET_R8_TO_A7_SYNC_REQ    0x400
#define OFFSET_R8_TO_A7_SYNC_RESP   0x480
#define OFFSET_R8_TO_A7_ASYNC_QUEUE 0x500

/* CP writes these diagnostic words; A7 may read them through shared AMP RAM. */
#define OFFSET_AMP_A7_TO_R8_IRQ_COUNT       0x050
#define OFFSET_AMP_A7_TO_R8_IRQ_LAST_STATUS 0x054

#define ASYNC_MSG_QUEUE_SIZE 10

struct amp_ctrl_msg {
    uint32_t cmd;
    uint32_t core_id;
    uint32_t evt_type;
    amp_result cmd_result;
    union {
        struct {
            uint32_t flash_addr;
            uint32_t mem_addr;
            uint32_t size;
            uint32_t op_type;
        } flash;
        struct {
            uint32_t log_id;
            uint32_t log_addr;
            uint32_t size;
            uint32_t op_type;
            uint32_t log_status;
            uint32_t pidx;
        } log;
        struct {
            uint32_t opcode;
            uint32_t seq;
            uint32_t data_len;
            uint8_t data[12];
        } apdiag_inline;
        struct {
            uint32_t opcode;
            uint32_t seq;
            uint32_t data_off;
            uint32_t data_len;
            uint32_t data_crc;
            uint32_t flags;
        } apdiag_ref;
    };
};

_Static_assert(sizeof(struct amp_ctrl_msg) == 40U,
               "amp_ctrl_msg ABI must remain compatible with CP");

typedef struct axi_dma_hw_desc {
        uint32_t src;
        uint32_t dst;
        uint32_t len;
        uint32_t direction;
        uint32_t ioc_en;
} axi_dma_hw_desc;

typedef struct dev_config {
        uint32_t dev_id;
        uint32_t chan_id;
        uint32_t irqn;
} DEV_CONFIG;

struct amp_async_queue {
    struct amp_ctrl_msg msgs[ASYNC_MSG_QUEUE_SIZE];
};

struct amp_share {
    // A7 → R8 通道状态
    volatile uint32_t a7_to_r8_sync_busy;
    volatile uint32_t a7_to_r8_async_write;
    volatile uint32_t a7_to_r8_async_read;
    
    // R8 → A7 通道状态
    volatile uint32_t r8_to_a7_sync_busy;
    volatile uint32_t r8_to_a7_async_write;
    volatile uint32_t r8_to_a7_async_read;
    
    // DMA 状态
    volatile uint32_t g_ps_dma_busy;
    volatile uint32_t g_phy_dma_busy;
    
    // 日志索引
    volatile uint32_t log_write_idx_ps;
    volatile uint32_t log_read_idx_ps;
    volatile uint32_t log_write_idx_phy;
    volatile uint32_t log_read_idx_phy;
    volatile uint32_t log_blk_num;
    volatile uint32_t amp_log_ready;
    
    // DMA 配置
    volatile DEV_CONFIG g_amp_ps_dma_config;
    volatile DEV_CONFIG g_amp_phy_dma_config;

    /* CP-owned diagnostics for the A7 -> R8 high interrupt line. */
    volatile uint32_t a7_to_r8_irq_count;
    volatile uint32_t a7_to_r8_irq_last_status;
    uint32_t reserved0;
    volatile uint32_t mainbuf_magic;
    volatile amp_mainbuf_region_t mainbuf_region;
} __attribute__((packed, aligned(4)));

_Static_assert(__builtin_offsetof(struct amp_share, mainbuf_magic) == AMP_MAINBUF_MAGIC_OFFSET,
               "AMP MAIN magic ABI offset");
_Static_assert(__builtin_offsetof(struct amp_share, mainbuf_region) == AMP_MAINBUF_REGION_OFFSET,
               "AMP MAIN region ABI offset");
_Static_assert(sizeof(amp_mainbuf_region_t) == 8u && sizeof(struct amp_share) == 0x68u &&
               sizeof(struct amp_share) <= OFFSET_A7_TO_R8_SYNC_REQ, "AMP MAIN header overlaps sync request");

_Static_assert(__builtin_offsetof(struct amp_share, a7_to_r8_irq_count) ==
               OFFSET_AMP_A7_TO_R8_IRQ_COUNT,
               "AMP IRQ count offset must remain compatible with CP");
_Static_assert(__builtin_offsetof(struct amp_share, a7_to_r8_irq_last_status) ==
               OFFSET_AMP_A7_TO_R8_IRQ_LAST_STATUS,
               "AMP IRQ status offset must remain compatible with CP");

struct amp_ctrl_dev {
    uint8_t *shared_base;
    uint8_t *ctrl_base;
    uint8_t *frnt_int_base;
    uint8_t *end_int_base;

    struct amp_share *amp_share;
    struct amp_ctrl_msg *a7_to_r8_sync_req;
    struct amp_ctrl_msg *a7_to_r8_sync_resp;
    struct amp_async_queue *a7_to_r8_async_queue;
    
    struct amp_ctrl_msg *r8_to_a7_sync_req;
    struct amp_ctrl_msg *r8_to_a7_sync_resp;
    struct amp_async_queue *r8_to_a7_async_queue;

    uint8_t *log_virt_base_ps;
    uint8_t *log_virt_base_phy;
    uint32_t log_phys_base_ps;
    uint32_t log_phys_base_phy;
    uint32_t log_total_ps_size;
    uint32_t log_total_phy_size;

    /* FLASH 分区配置 */
    uint32_t nvm_offset;
    uint32_t nvm_size;

    SemaphoreHandle_t lock;
    SemaphoreHandle_t g_log_buf_lock;
    SemaphoreHandle_t cmd_semaphore;
    TaskHandle_t event_work;

    struct amp_ctrl_msg event_fifo[AMP_EVENT_FIFO_DEPTH];
    uint8_t fifo_head;
    uint8_t fifo_tail;
    bool fifo_full;
};

typedef void (*amp_event_callback_t)(struct amp_ctrl_msg *msg, void *data,
                                      uint32_t data_len, void *ctx);
typedef void (*amp_apdiag_callback_t)(const struct amp_ctrl_msg *msg, void *ctx);
typedef void (*amp_voice_callback_t)(const struct amp_ctrl_msg *msg, void *ctx);

typedef struct {
    int (*read)(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, void *data);
    int (*write)(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, const void *data);
    int (*erase)(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size);
    uint32_t erase_size;
    uint32_t total_size;
} flash_ops_t;

int  amp_ctrl_init(void);
int  amp_ctrl_deinit(void);
/* After amp_ctrl_init(), valid output pointer. 1=CP published, 0=not yet. */
int amp_ctrl_get_mainbuf_region(amp_mainbuf_region_t *region);
void amp_ctrl_register_event_callback(amp_event_callback_t cb, void *ctx);
void amp_ctrl_register_apdiag_callback(amp_apdiag_callback_t cb, void *ctx);
void amp_ctrl_register_voice_callback(amp_voice_callback_t cb, void *ctx);
void amp_ctrl_register_flash_ops(const flash_ops_t *ops);

void amp_ctrl_set_log_buffers(uint8_t *ps_base, uint8_t *phy_base);

int  amp_ctrl_send_cmd_sync(uint32_t cmd, struct amp_ctrl_msg msg, int timeout_ms);
/* Task-context APDiag-only async producer. Wake uses the CM3 SYS path instead. */
int  amp_ctrl_send_a7_async_msg(const struct amp_ctrl_msg *msg);
int  amp_ctrl_handle_cmd(struct amp_ctrl_msg *msg);

static inline bool amp_event_fifo_empty(struct amp_ctrl_dev *amp) {
    return !amp->fifo_full && (amp->fifo_head == amp->fifo_tail);
}

static inline bool amp_event_fifo_full(struct amp_ctrl_dev *amp) {
    return amp->fifo_full;
}

static inline bool amp_event_fifo_push(struct amp_ctrl_dev *amp,
                                       const struct amp_ctrl_msg *msg,
                                       bool is_high_prio)
{
    int used;
    if (amp->fifo_full) {
        used = AMP_EVENT_FIFO_DEPTH;
    } else if (amp->fifo_head >= amp->fifo_tail) {
        used = amp->fifo_head - amp->fifo_tail;
    } else {
        used = AMP_EVENT_FIFO_DEPTH - (amp->fifo_tail - amp->fifo_head);
    }

    if (is_high_prio) {
        if (used >= AMP_EVENT_FIFO_DEPTH) {
            return false;
        }
    } else {
        if (used >= AMP_EVENT_FIFO_DEPTH - AMP_HIGH_PRIO_RESERVED_SLOTS) {
            return false;
        }
    }

    memcpy(&amp->event_fifo[amp->fifo_head], msg, sizeof(*msg));
    amp->fifo_head = (amp->fifo_head + 1) % AMP_EVENT_FIFO_DEPTH;
    if (amp->fifo_head == amp->fifo_tail)
        amp->fifo_full = true;

    return true;
}

static inline bool amp_event_fifo_pop(struct amp_ctrl_dev *amp, struct amp_ctrl_msg *msg) {
    if (amp_event_fifo_empty(amp))
        return false;

    memcpy(msg, &amp->event_fifo[amp->fifo_tail], sizeof(*msg));
    amp->fifo_tail = (amp->fifo_tail + 1) % AMP_EVENT_FIFO_DEPTH;
    amp->fifo_full = false;
    return true;
}

#endif
