/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cplog_trace_relay.c
Description : CP log capture and trace forwarding.
History:
***************************************************************************/

#include "u560_cplog_trace_relay.h"

#if ENABLE_U560_CONTROL_PLANE

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "basic_state.h"
#include "basic_io.h"
#include "bsp_cache.h"
#include "mem_share.h"
#include "u560_addr.h"
#include "u560_cpcomm.h"
#include "u560_cp_assert_store.h"
#include "u560_cp_assert_pages.h"
#include "u560_cp_assert_reason.h"
#include "u560_crash_info.h"
#include "nand_lfs_port.h"
#include "usb_cdc_handle.h"
#include "usb_ch9.h"
#include "usb_wrapper.h"
#include "usb_trace_if.h"

#define TRACE_OCM_LOG_TEST  __attribute__((section(".ps_phy_ocm_s"), aligned(64)))
#define TRACE_OCM_LOG_HEAD  __attribute__((section(".ps_phy_ocm_hdr"), aligned(64)))
#define TRACE_OCM_LOG_TEST1 __attribute__((section(".ps_phy_ocm_s1"), aligned(64)))
#define TRACE_OCM_LOG_TEST2 __attribute__((section(".ps_phy_ocm_s2"), aligned(64)))
#define TRACE_OCM_LOG_TEST3 __attribute__((section(".ps_phy_ocm_s3"), aligned(64)))

#define TRC_LOG_BUFFER_PAGE_COUNT   4
#define TRC_LOG_BUFFER_PAGE_SIZE    (8 * 1024)
#define TRC_LOG_NORMAL_QUEUE_LEN    8
#define TRC_LOG_LARGE_QUEUE_LEN     4
#define TRC_DUMP_DEBUG_DEPTH        256
#define TRCDUMP_MEM_MAX_AREAS       2
#define TRC_USR_MAX_PAGE_NUM        2
#define TRC_NORMAL_USER_NUM         3
#define TRC_USR_MAX_NUM             4
#define TRCDUMP_SEGMENT_LEN         8192u
#define PAGE_STATUS_FREE            0
#define PAGE_STATUS_WRITE           1
#define PAGE_STATUS_READ            2
/* The page pool is only 2 users x 4 x 8 KiB, so the drain task must keep
 * making progress even while the WiFi/usb-data plane saturates the CPU
 * (field-test log loss). Priority 11 puts cp_log above tcpip(9) and the
 * bursty RNDIS-rx/SDIO-DATRX group(10); radio-critical threads (FHOST 11
 * peers, RNDIS tx 12, SDIO OOB 13, WiFi main 15) still outrank it, and the
 * task only runs short send transactions, so lower-priority work is not
 * starved in return. */
#define U560_CPLOG_TRACE_TASK_PRIO  11U
#define U560_CPLOG_DUMP_TASK_PRIO   7U
#define U560_CPLOG_TRACE_TASK_STACK 4096U
#define U560_CPLOG_TRACE_WAIT_MS    20U
#define U560_CPLOG_TRACE_TX_MS      1000U
#define U560_TRACE_SHARE_ALIGN      64u
#define U560_CPASSERT_DUMP_INT_MASK 0x1000u
#define U560_CPASSERT_DUMP_SEG_LEN  8192u
#define U560_PS_MSG_TRACE           0x02u
#define U560_FRAME_HEADER_LEN       8u
#define U560_COM_HEADER_LEN         12u
#define U560_MSG_HEADER_LEN         24u
#define U560_TRACE_STR_HEAD_LEN     (U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN + U560_MSG_HEADER_LEN)
#define U560_OM_THREAD_ID           25u
#define U560_ADMIN_LOG_LEVEL_FATAL  0x00000001u
#define U560_PHY_LOG_LEVEL_FATAL    0x00000101u
#define CP_ASSERT_DUMP_NOTIFY_MAGIC   0x44554d50u
#define CP_ASSERT_DUMP_NOTIFY_VERSION 1u
#define CP_ASSERT_DUMP_F_ASSERT_CMD   (1u << 0)
#define CP_ASSERT_DUMP_F_ASSERT_DATA  (1u << 1)
#define CP_ASSERT_DUMP_F_HAS_REMAIN   (1u << 2)
#define CP_ASSERT_DUMP_F_HAS_PS_DUMP  (1u << 3)
#define CP_ASSERT_DUMP_F_HAS_PHY_DUMP (1u << 4)
#define CP_ASSERT_DUMP_F_SILENT_RESET (1u << 5)
#define U560_TRACE_SHARE_HEAD_RESERVE \
    ((sizeof(chip_common_mem_share_ctl_t) + (U560_TRACE_SHARE_ALIGN - 1u)) & ~(U560_TRACE_SHARE_ALIGN - 1u))

#ifndef U560_CPLOG_TRACE_POLL_FALLBACK_ENABLE
#define U560_CPLOG_TRACE_POLL_FALLBACK_ENABLE 0
#endif

typedef volatile int32_t Atomic;

typedef enum
{
    TRC_DEV_SYNC_MODE = 0,
    TRC_DEV_ASYNC_MODE = 1,
    TRC_DEV_ASSERT_MODE = 2
} trcDevMode_e;

typedef enum
{
    TRC_NO_ERROR = 0,
    TRC_ERR_QUEUE_UNDERFLOW = 1,
    TRC_ERR_QUEUE_FULL = 2
} trcErrorId_e;

typedef struct
{
    uint16_t segInd;
    uint8_t tSeg;
    uint8_t segIdx;
} trcSegInfo_t;

typedef struct
{
    unsigned short Status;
    unsigned short BytesRemaining;
    uint32_t itemNum;
    uint32_t startTime;
    uint32_t startSeqNo;
    uint32_t flushSize;
    char *WritePointer;
    char *basePointer;
} PageType;

typedef struct trace_cell_msg
{
    uint16_t uid;
    uint16_t memType;
    union
    {
        uint32_t pageIndex;
        trcSegInfo_t segInfo;
    } u;
    uint32_t tbytes;
    uint32_t itemNum;
    uint32_t lastId;
    uint32_t *dptr;
    uint32_t time;
} TRACE_CELL_MSG;

typedef struct
{
    Atomic wIndex;
    Atomic rIndex;
    uint32_t intrCnt;
    uint32_t trcSndErrCnt;
    uint32_t trcTaskCnt;
    uint32_t trcRunCnt;
    uint32_t trcEpSendCnt;
    uint32_t trcCompleteCnt;
    uint32_t trcLostCnt;
} PAGE_RECORD_INFO;

typedef struct
{
    TRACE_CELL_MSG tranSegBlock;
    uint8_t *pStartAddr;
} tranSegCtrl_t;

typedef struct
{
    Atomic widx;
    Atomic ridx;
    Atomic maxLen;
    Atomic depth;
    TRACE_CELL_MSG *pMsgVec;
} msgQueue_t;

typedef struct
{
    int32_t headerSize;
    int16_t pageSize;
    int16_t pageNum;
    int32_t totalBytesRemaining;
    int16_t currentWritePage;
    int16_t lastPage;
    PageType trcPageInfo[TRC_LOG_BUFFER_PAGE_COUNT];
    uint8_t *trcDataBuffer;
    uint8_t (*pData)[TRC_LOG_BUFFER_PAGE_SIZE];
    PAGE_RECORD_INFO pageRecordInfo;
} trcPageBufCtrl_t;

typedef struct
{
    uint32_t lSeqNum;
    tranSegCtrl_t tranSeg;
    msgQueue_t msgQueue;
} trcUserCtrl_t;

typedef struct
{
    uint32_t magic;
    uint32_t packSize;
    uint8_t areaNum;
    uint8_t restart;
    uint8_t msgType;
    uint8_t ctrlFlag;
    uint32_t time;
    uint32_t recordNum;
    uint8_t mType;
    uint8_t areaIdx;
    uint16_t segIdx;
    uint32_t superSfn;
    uint16_t absSlot;
    uint16_t version;
} TrcDumpHeader_t;

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t flags;
    uint32_t assertCmdAddr;
    uint32_t assertCmdLen;
    uint32_t assertDataAddr;
    uint32_t assertDataLen;
    uint32_t psLastStringAddr;
    uint32_t psLastStringLen;
    uint32_t phyLastStringAddr;
    uint32_t phyLastStringLen;
    uint32_t dumpSegLen;
    uint32_t reserved[3];
} CpAssertDumpNotify_t;

typedef struct
{
    CpAssertDumpNotify_t notify;
    uint32_t irq_count;
} cp_assert_event_t;

typedef struct
{
    uint8_t *pAreaAddr;
    uint32_t areaSize;
} TrcMemArea_t;

typedef struct
{
    uint8_t memType;
    uint8_t areaNum;
    uint16_t absSlot;
    int32_t superSfn;
    TrcMemArea_t areas[TRCDUMP_MEM_MAX_AREAS];
} TrcMemDumpDef_t;

typedef struct
{
    int16_t cnt;
    uint8_t version;
    uint8_t user;
    uint32_t memBitmap;
    uint32_t dumpMemReady;
    uint32_t lastRecordCnt;
    uint32_t assertStringAddr;
    uint16_t trcId;
    uint16_t trcMode;
    TrcMemDumpDef_t memDesc[32];
    void (*sendStringLog)(const char *str);
    void (*logOutLowLevel)(const char *log, size_t size, uint8_t traceMode);
} TrcMemDumpCtrl_t;

typedef struct
{
    trcPageBufCtrl_t trcPageBufCtrl[TRC_USR_MAX_NUM];
    uint8_t phyLogBuffer[TRC_LOG_BUFFER_PAGE_COUNT][TRC_LOG_BUFFER_PAGE_SIZE];
    uint8_t psLogBuffer[TRC_LOG_BUFFER_PAGE_COUNT][TRC_LOG_BUFFER_PAGE_SIZE];
    TrcMemDumpCtrl_t phyDumpCtrl;
    TrcMemDumpCtrl_t psDumpCtrl;
    CpAssertDumpNotify_t assertDumpNotify;
} TrcShareBufCtrl_t;

typedef struct
{
    void *msgCntSema;
    trcUserCtrl_t trcUserCtrl[TRC_USR_MAX_NUM];
    TRACE_CELL_MSG trcCell;
    void *devPtr;
    trcDevMode_e devMode;
    uint8_t *pFreeAddr;
    uint16_t usrId;
    uint16_t memType;
    uint32_t relFlg;
    uint32_t totalFreeCnt;
    uint16_t segInCnt;
    uint16_t tbNoComCnt;
    trcErrorId_e lastError;
    uint32_t trcPsReqCnt;
    uint32_t trcPhyReqCnt;
    uint32_t trcUsbDoneCnt;
} TRC_HANDLE_INFO;

TRACE_OCM_LOG_HEAD uint8_t g_trace_shared_head_reserve[U560_TRACE_SHARE_HEAD_RESERVE];
TRACE_OCM_LOG_TEST TrcShareBufCtrl_t g_trcShareBuf;
TRACE_OCM_LOG_TEST1 TRACE_CELL_MSG g_traceCellMsg[TRC_NORMAL_USER_NUM][TRC_LOG_NORMAL_QUEUE_LEN];
TRACE_OCM_LOG_TEST2 TRACE_CELL_MSG g_tracePsCellMsg[TRC_LOG_LARGE_QUEUE_LEN];
TRACE_OCM_LOG_TEST3 TRC_HANDLE_INFO g_trcHandleInfo;
static uint8_t s_cpassert_dump_tx_buf[sizeof(TrcDumpHeader_t) + U560_CPASSERT_DUMP_SEG_LEN];

typedef char trace_share_head_reserve_must_be_0xc0[(U560_TRACE_SHARE_HEAD_RESERVE == 0xc0u) ? 1 : -1];

typedef struct
{
    TaskHandle_t task;
    TaskHandle_t dump_task;
    TaskHandle_t tx_wait_task;
    volatile uint32_t tx_busy;
    volatile uint32_t init_done;
    volatile uint32_t usb_enabled;
    volatile uint32_t dump_active;
    volatile uint32_t irq_count;
    volatile uint32_t wake_count;
    volatile uint32_t tx_count;
    volatile uint32_t tx_fail_count;
    volatile uint32_t drop_count;
    volatile uint32_t dump_irq_count;
    volatile uint32_t dump_wake_count;
    volatile uint32_t dump_run_count;
    volatile uint32_t dump_skip_count;
    volatile uint32_t dump_last_seq;
    volatile uint32_t dump_request_count;
    volatile uint32_t dump_force_pending;
    volatile uint32_t saved_valid;
    cp_assert_event_t saved_event;
    volatile uint32_t save_count;
    volatile uint32_t save_fail_count;
    volatile int32_t last_save_ret;
    volatile int32_t last_tx_ret;
    /* Loss-analysis statistics. All fields are written only by the cp_log
     * task (single writer); get_diag reads them without a lock — worst case
     * a watermark lags one pump behind, which is fine for diagnostics. */
    volatile uint32_t tx_bytes;
    volatile uint32_t tx_max_ticks;
    volatile uint32_t tx_slow_cnt;
    volatile uint32_t tx_ret_closed_cnt;
    volatile uint32_t tx_ret_busy_cnt;
    volatile uint32_t tx_ret_eperr_cnt;
    volatile uint32_t tx_ret_timeout_cnt;
    volatile uint32_t tx_ret_owner_cnt;
    volatile uint32_t ps_qdepth_max;
    volatile uint32_t phy_qdepth_max;
    volatile uint32_t ps_freepages_min;
    volatile uint32_t phy_freepages_min;
    volatile uint32_t pending_bytes_max;
    volatile uint32_t starve_wake_cnt;
    volatile uint32_t pumped_per_wake_max;
} u560_cplog_trace_relay_state_t;

/* Snapshot used to compute per-window deltas in get_diag; written only by
 * get_diag callers (CLI context), read-modify-write races are benign. */
typedef struct
{
    uint32_t valid;
    uint32_t tick;
    uint32_t tx_count;
    uint32_t tx_bytes;
    uint32_t irq_count;
    uint32_t wake_count;
    uint32_t ps_req;
    uint32_t phy_req;
    uint32_t ps_lost;
    uint32_t phy_lost;
} cplog_diag_window_prev_t;

static cplog_diag_window_prev_t s_diag_window_prev;

static u560_cplog_trace_relay_state_t s_trace_relay;

static volatile uint8_t s_cplog_open;

static void prvBarrier(void)
{
    __asm volatile("dmb sy" : : : "memory");
}

static uint32_t prvTick32(void)
{
    return (uint32_t)xTaskGetTickCount();
}

static void prvSetUintValue(uint8_t *dst, uint32_t value)
{
    if (dst == (uint8_t *)0)
    {
        return;
    }

    dst[0] = (uint8_t)(value & 0xffu);
    dst[1] = (uint8_t)((value >> 8) & 0xffu);
    dst[2] = (uint8_t)((value >> 16) & 0xffu);
    dst[3] = (uint8_t)((value >> 24) & 0xffu);
}

static void prvSetSocHead(uint8_t *logMessage, uint32_t msgSize, uint8_t msgType)
{
    uint32_t *pWord = (uint32_t *)logMessage;
    static uint32_t s_record_num;

    if (logMessage == (uint8_t *)0)
    {
        return;
    }

    pWord[0] = 0x7f7f7f7fu;
    pWord[1] = msgSize;
    pWord[2] = ((uint32_t)msgType) << 16;
    pWord[3] = prvTick32();
    pWord[4] = s_record_num++;
}

static CpAssertDumpNotify_t *prvGetAssertDumpNotify(void)
{
    return &g_trcShareBuf.assertDumpNotify;
}

static void prvSyncApUsbShareState(int enabled, int log_open)
{
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();

    if (chipMemShrCtrPtr == (volatile chip_common_mem_share_ctl_t *)0)
    {
        return;
    }

    /* ap_start is the coarse AP-online handshake used by CM3 SYS vserial and
     * should stay asserted once CA7 is up. USB relay enable only controls the
     * finer-grained ap_useusb ownership state. */
    chipMemShrCtrPtr->ap_start = 1;
    chipMemShrCtrPtr->ap_useusb = (enabled != 0) ?
        (int16_t)((log_open != 0) ? CHIP_AP_USB_LOG_OPEN : CHIP_AP_USB_ENABLED) :
        CHIP_AP_USB_DISABLED;

    prvBarrier();
}

static void prvQueueAdvance(msgQueue_t *queue)
{
    int32_t ridx = queue->ridx + 1;

    if (ridx >= queue->maxLen)
    {
        ridx = 0;
    }

    prvBarrier();
    queue->ridx = ridx;
    prvBarrier();
}

static int prvSharedReady(void)
{
    const msgQueue_t *ps_q = &g_trcHandleInfo.trcUserCtrl[0].msgQueue;
    const msgQueue_t *phy_q = &g_trcHandleInfo.trcUserCtrl[1].msgQueue;

    if ((ps_q->maxLen != TRC_LOG_NORMAL_QUEUE_LEN) ||
        (phy_q->maxLen != TRC_LOG_NORMAL_QUEUE_LEN))
    {
        return 0;
    }

    if ((g_trcShareBuf.trcPageBufCtrl[0].pageNum != TRC_LOG_BUFFER_PAGE_COUNT) ||
        (g_trcShareBuf.trcPageBufCtrl[1].pageNum != TRC_LOG_BUFFER_PAGE_COUNT))
    {
        return 0;
    }

    return 1;
}

static int prvQueuePeek(uint8_t usr, TRACE_CELL_MSG *msg)
{
    volatile msgQueue_t *queue;
    int32_t ridx;
    int32_t widx;

    if ((usr >= TRC_USR_MAX_PAGE_NUM) || (msg == (TRACE_CELL_MSG *)0))
    {
        return 0;
    }

    queue = &g_trcHandleInfo.trcUserCtrl[usr].msgQueue;
    if ((queue->maxLen <= 0) || (queue->pMsgVec == (TRACE_CELL_MSG *)0))
    {
        return 0;
    }

    ridx = queue->ridx;
    widx = queue->widx;
    if (ridx == widx)
    {
        return 0;
    }

    *msg = queue->pMsgVec[ridx];
    return 1;
}

static uint32_t prvQueueDepth(uint8_t usr)
{
    const volatile msgQueue_t *queue;
    int32_t depth;

    if (usr >= TRC_USR_MAX_PAGE_NUM)
    {
        return 0u;
    }

    queue = &g_trcHandleInfo.trcUserCtrl[usr].msgQueue;
    if ((queue->maxLen <= 0) || (queue->pMsgVec == (TRACE_CELL_MSG *)0))
    {
        return 0u;
    }

    depth = queue->widx - queue->ridx;
    if (depth < 0)
    {
        depth += queue->maxLen;
    }
    return (uint32_t)depth;
}

static uint32_t prvFreePageCount(uint8_t usr)
{
    const volatile trcPageBufCtrl_t *ctrl;
    uint32_t free_cnt = 0u;
    uint32_t i;

    if (usr >= TRC_USR_MAX_PAGE_NUM)
    {
        return 0u;
    }

    ctrl = &g_trcShareBuf.trcPageBufCtrl[usr];
    for (i = 0u; i < TRC_LOG_BUFFER_PAGE_COUNT; i++)
    {
        if (ctrl->trcPageInfo[i].Status == PAGE_STATUS_FREE)
        {
            free_cnt++;
        }
    }
    return free_cnt;
}

/* Bytes still queued for USB across both users — the instantaneous burst
 * backlog the drain path still has to get through. */
static uint32_t prvPendingBytes(void)
{
    const volatile msgQueue_t *queue;
    uint32_t total = 0u;
    int32_t depth;
    int32_t idx;
    uint32_t usr;

    for (usr = 0u; usr < TRC_USR_MAX_PAGE_NUM; usr++)
    {
        queue = &g_trcHandleInfo.trcUserCtrl[usr].msgQueue;
        if ((queue->maxLen <= 0) || (queue->pMsgVec == (TRACE_CELL_MSG *)0))
        {
            continue;
        }

        depth = (int32_t)prvQueueDepth(usr);
        idx = queue->ridx;
        while (depth > 0)
        {
            total += queue->pMsgVec[idx].tbytes;
            idx++;
            if (idx >= queue->maxLen)
            {
                idx = 0;
            }
            depth--;
        }
    }
    return total;
}

/* Called once per pump iteration: refreshes the backpressure watermarks that
 * tell apart "CP produces faster than the drain" (depth grows, free pages
 * shrink) from "drain stalled" (tx failures, starved wakes). */
static void prvUpdateBackpressureStats(void)
{
    uint32_t ps_depth = prvQueueDepth(0u);
    uint32_t phy_depth = prvQueueDepth(1u);
    uint32_t ps_free = prvFreePageCount(0u);
    uint32_t phy_free = prvFreePageCount(1u);
    uint32_t pending = prvPendingBytes();

    if (ps_depth > s_trace_relay.ps_qdepth_max)
    {
        s_trace_relay.ps_qdepth_max = ps_depth;
    }
    if (phy_depth > s_trace_relay.phy_qdepth_max)
    {
        s_trace_relay.phy_qdepth_max = phy_depth;
    }
    if (ps_free < s_trace_relay.ps_freepages_min)
    {
        s_trace_relay.ps_freepages_min = ps_free;
    }
    if (phy_free < s_trace_relay.phy_freepages_min)
    {
        s_trace_relay.phy_freepages_min = phy_free;
    }
    if (pending > s_trace_relay.pending_bytes_max)
    {
        s_trace_relay.pending_bytes_max = pending;
    }
}

static int prvSelectNext(TRACE_CELL_MSG *selected)
{
    TRACE_CELL_MSG ps_msg;
    TRACE_CELL_MSG phy_msg;
    int have_ps;
    int have_phy;

    if (selected == (TRACE_CELL_MSG *)0)
    {
        return 0;
    }

    have_ps = prvQueuePeek(0u, &ps_msg);
    have_phy = prvQueuePeek(1u, &phy_msg);

    if ((have_ps == 0) && (have_phy == 0))
    {
        return 0;
    }

    if ((have_ps != 0) && (have_phy != 0))
    {
        uint32_t ps_depth = prvQueueDepth(0u);
        uint32_t phy_depth = prvQueueDepth(1u);

        /* Prefer PHY unless PS has more queued pages and exceeds two pages. */
        if ((phy_depth >= ps_depth) || (ps_depth <= 2u))
        {
            *selected = phy_msg;
        }
        else
        {
            *selected = ps_msg;
        }
        return 1;
    }

    *selected = (have_ps != 0) ? ps_msg : phy_msg;
    return 1;
}

static void prvPageReadComplete(uint8_t usr, uint32_t page_index)
{
    volatile trcPageBufCtrl_t *ctrl;
    volatile PageType *page;
    uint8_t *base;

    if ((usr >= TRC_USR_MAX_PAGE_NUM) || (page_index >= TRC_LOG_BUFFER_PAGE_COUNT))
    {
        return;
    }

    ctrl = &g_trcShareBuf.trcPageBufCtrl[usr];
    page = &ctrl->trcPageInfo[page_index];
    base = (usr == 0u) ? &g_trcShareBuf.psLogBuffer[page_index][0]
                       : &g_trcShareBuf.phyLogBuffer[page_index][0];

    page->BytesRemaining = TRC_LOG_BUFFER_PAGE_SIZE;
   
    page->itemNum = 0u;
    page->flushSize = 0u;
    page->basePointer = (char *)base;
    page->WritePointer = (char *)base;
    page->Status = PAGE_STATUS_FREE;

    ctrl->pageRecordInfo.rIndex = (Atomic)page_index;
    ctrl->pageRecordInfo.trcCompleteCnt++;
    g_trcHandleInfo.trcUsbDoneCnt++;
    //io_printf("send done usr=%d ,pageinx = %d\n",usr,page_index);
    prvBarrier();
}

static int32_t prvTraceTxDone(void *pPara, uint8_t usbInitState, uint8_t isInIsr)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    TaskHandle_t wait_task;
    UBaseType_t saved_mask;

    if (pPara != NULL)
    {
        *(volatile int *)pPara = (usbInitState != USB_NULL_MODE) ? 0 :
                                 ((UsbHandleInfo.xUsbLogVCPState == VCP_STATE_OPEN) ? -4 : -2);
    }

    wait_task = s_trace_relay.tx_wait_task;
    s_trace_relay.tx_busy = 0u;
    s_trace_relay.tx_wait_task = NULL;

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if (u560_usb_trace_get_owner() == U560_TRACE_VCP_OWNER_CPLOG)
    {
        u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
    }
    if (UsbHandleInfo.pUsbTransDoneCb == prvTraceTxDone)
    {
        UsbHandleInfo.pUsbTransDoneCb = NULL;
        UsbHandleInfo.pPara = NULL;
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);

    if (wait_task != NULL)
    {
        if (isInIsr != 0u)
        {
            vTaskNotifyGiveFromISR(wait_task, &xHigherPriorityTaskWoken);
            portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
        }
        else
        {
            xTaskNotifyGive(wait_task);
        }
    }

    return 0;
}

static int prvUsbTraceSend(const uint8_t *buf, uint32_t len)
{
    TickType_t start_tick;
    UBaseType_t saved_mask;
    volatile int result = 1;
    int timed_out = 0;

    if ((buf == (const uint8_t *)0) || (len == 0u))
    {
        s_trace_relay.last_tx_ret = -1;
        return -1;
    }

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if ((UsbInstance.PrivateData == 0) || (UsbHandleInfo.xUsbInitState == USB_NULL_MODE) ||
        (UsbHandleInfo.xUsbLogVCPState != VCP_STATE_OPEN))
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        s_trace_relay.last_tx_ret = -2;
        return -2;
    }

    if ((u560_usb_trace_get_owner() != U560_TRACE_VCP_OWNER_NONE) &&
        (u560_usb_trace_get_owner() != U560_TRACE_VCP_OWNER_CPLOG))
    {
        s_trace_relay.last_tx_ret = -6;
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        return -6;
    }

    if (s_trace_relay.tx_busy != 0u)
    {
        s_trace_relay.last_tx_ret = -3;
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        return -3;
    }

    /* Declare CPLOG ownership of the trace IN endpoint so the serial
     * bridge can see it before overwriting the callback slot. */
    u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_CPLOG);

    UsbHandleInfo.pUsbTransDoneCb = prvTraceTxDone;
    UsbHandleInfo.pPara = (void *)&result;

    prvBarrier();
    s_trace_relay.tx_busy = 1u;
    s_trace_relay.tx_wait_task = xTaskGetCurrentTaskHandle();
    if (EpBufferSend(UsbInstance.PrivateData, USB_TRACE_IN_EP, (void *)buf, len) != XST_SUCCESS)
    {
        s_trace_relay.tx_busy = 0u;
        s_trace_relay.tx_wait_task = NULL;
        s_trace_relay.last_tx_ret = -4;
        if (u560_usb_trace_get_owner() == U560_TRACE_VCP_OWNER_CPLOG)
        {
            u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
        }
        if (UsbHandleInfo.pUsbTransDoneCb == prvTraceTxDone)
        {
            UsbHandleInfo.pUsbTransDoneCb = NULL;
            UsbHandleInfo.pPara = NULL;
        }
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        return -4;
    }

    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
    start_tick = xTaskGetTickCount();
    while (result == 1)
    {
        if (!timed_out && ((xTaskGetTickCount() - start_tick) >= pdMS_TO_TICKS(U560_CPLOG_TRACE_TX_MS)))
        {
            saved_mask = taskENTER_CRITICAL_FROM_ISR();
            if (result == 1)
            {
                if (s_trace_relay.tx_wait_task == s_trace_relay.dump_task)
                {
                    /* The dump sender has a bounded wait. Detach its stack result. */
                    UsbHandleInfo.pPara = NULL;
                    s_trace_relay.tx_wait_task = NULL;
                    result = -5;
                }
                else
                {
                    /* Keep this page until completion or a confirmed USB reset. */
                    s_trace_relay.tx_ret_timeout_cnt++;
                    timed_out = 1;
                }
                s_trace_relay.last_tx_ret = -5;
            }
            taskEXIT_CRITICAL_FROM_ISR(saved_mask);
            continue;
        }

        if (UsbHandleInfo.xUsbInitState == USB_POLL_MODE)
        {
            UsbPollHandler(UsbHandleInfo.xUsbInstancePtr);
        }

        (void)ulTaskNotifyTake(pdTRUE, (timed_out && UsbHandleInfo.xUsbInitState != USB_POLL_MODE) ?
                                       portMAX_DELAY : 1u);
    }

    s_trace_relay.last_tx_ret = result;
    return result;
}

static int prvSendTraceString(const char *str, uint32_t fatal_level)
{
    static uint8_t logMessage[256] __attribute__((aligned(4)));
    int len;
    uint32_t msgSize;

    if (str == (const char *)0)
    {
        return -1;
    }

    if (s_trace_relay.tx_busy) return -3;
    memset(logMessage, 0, sizeof(logMessage));
    len = snprintf((char *)&logMessage[U560_TRACE_STR_HEAD_LEN],
                   sizeof(logMessage) - U560_TRACE_STR_HEAD_LEN,
                   "%s",
                   str);
    if (len < 0)
    {
        return -1;
    }
    if ((size_t)len >= (sizeof(logMessage) - U560_TRACE_STR_HEAD_LEN))
    {
        len = (int)(sizeof(logMessage) - U560_TRACE_STR_HEAD_LEN - 1u);
    }

    msgSize = (uint32_t)len + U560_MSG_HEADER_LEN + U560_COM_HEADER_LEN;
    prvSetSocHead(logMessage, msgSize, U560_PS_MSG_TRACE);
    prvSetUintValue(&logMessage[U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN], msgSize - U560_COM_HEADER_LEN);
    prvSetUintValue(&logMessage[U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN + 4u], 0u);
    prvSetUintValue(&logMessage[U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN + 8u], fatal_level >> 8);
    prvSetUintValue(&logMessage[U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN + 12u], U560_OM_THREAD_ID);
    prvSetUintValue(&logMessage[U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN + 16u], fatal_level >> 8);
    prvSetUintValue(&logMessage[U560_FRAME_HEADER_LEN + U560_COM_HEADER_LEN + 20u], fatal_level & 0xffu);

    /* DCache must be flushed so USB DMA sees the latest buffer contents. */
    bsp_dcache_clean_range((uintptr_t)logMessage, (size_t)(U560_TRACE_STR_HEAD_LEN + (uint32_t)len));

    return prvUsbTraceSend(logMessage, U560_TRACE_STR_HEAD_LEN + (uint32_t)len);
}

static int prvSendUserString(uint8_t user, const char *str)
{
    return prvSendTraceString(str, (user == 0u) ? U560_PHY_LOG_LEVEL_FATAL : U560_ADMIN_LOG_LEVEL_FATAL);
}

static int prvSendDumpChunk(const TrcDumpHeader_t *hdr, const uint8_t *payload, uint32_t payload_len)
{
    uint32_t total_len;

    if (hdr == (const TrcDumpHeader_t *)0)
    {
        return -1;
    }

    if (payload_len > U560_CPASSERT_DUMP_SEG_LEN)
    {
        return -1;
    }

    if (s_trace_relay.tx_busy) return -3;
    memcpy(s_cpassert_dump_tx_buf, hdr, sizeof(*hdr));
    total_len = (uint32_t)sizeof(*hdr);
    if ((payload != (const uint8_t *)0) && (payload_len != 0u))
    {
        /* CP memory may share a cached section with the MAIN extension.
         * Preserve AP dirty lines and discard stale CP data before reading. */
        bsp_dcache_clean_invalidate_range((uintptr_t)payload, payload_len);
        memcpy(&s_cpassert_dump_tx_buf[total_len], payload, payload_len);
        total_len += payload_len;
    }

    /* DCache must be flushed so USB DMA sees the latest buffer contents. */
    bsp_dcache_clean_range((uintptr_t)s_cpassert_dump_tx_buf, total_len);

    return prvUsbTraceSend(s_cpassert_dump_tx_buf, total_len);
}

static int prvPumpOneInternal(int allow_when_dump_active)
{
    TRACE_CELL_MSG msg;
    int send_ret;
    uint32_t start_tick;
    uint32_t elapsed_ticks;

    if ((s_trace_relay.usb_enabled == 0u) || (prvSharedReady() == 0))
    {
        return 0;
    }

    if ((s_trace_relay.dump_active != 0u) && (allow_when_dump_active == 0))
    {
        return 0;
    }

    if (prvSelectNext(&msg) == 0)
    {
        return 0;
    }

    prvUpdateBackpressureStats();

    //io_printf("slect msg =%d,pageinx=%d\n",msg.uid,msg.u.pageIndex);
    if ((msg.uid >= TRC_USR_MAX_PAGE_NUM) || (msg.u.pageIndex >= TRC_LOG_BUFFER_PAGE_COUNT) ||
        (msg.tbytes == 0u) || (msg.tbytes > TRC_LOG_BUFFER_PAGE_SIZE) || (msg.dptr == (uint32_t *)0))
    {
        s_trace_relay.drop_count++;
        prvQueueAdvance(&g_trcHandleInfo.trcUserCtrl[msg.uid & 0x1u].msgQueue);
        return 1;
    }

    start_tick = prvTick32();
    send_ret = prvUsbTraceSend((const uint8_t *)msg.dptr, msg.tbytes);
    elapsed_ticks = prvTick32() - start_tick;
    if (elapsed_ticks > s_trace_relay.tx_max_ticks)
    {
        s_trace_relay.tx_max_ticks = elapsed_ticks;
    }
    /* >= 2 ticks means the USB completion did not land within the tick the
     * send loop went to sleep on — scheduling or host-polling latency. */
    if (elapsed_ticks >= 2u)
    {
        s_trace_relay.tx_slow_cnt++;
    }

    if (send_ret != 0)
    {
        s_trace_relay.tx_fail_count++;
        switch (send_ret)
        {
        case -2:
            s_trace_relay.tx_ret_closed_cnt++;
            break;
        case -3:
            s_trace_relay.tx_ret_busy_cnt++;
            break;
        case -4:
            s_trace_relay.tx_ret_eperr_cnt++;
            break;
        case -5:
            s_trace_relay.tx_ret_timeout_cnt++;
            break;
        case -6:
            s_trace_relay.tx_ret_owner_cnt++;
            break;
        default:
            break;
        }
        return 0;
    }

    s_trace_relay.tx_bytes += msg.tbytes;
    prvPageReadComplete((uint8_t)msg.uid, msg.u.pageIndex);
    prvQueueAdvance(&g_trcHandleInfo.trcUserCtrl[msg.uid].msgQueue);
    s_trace_relay.tx_count++;
    return 1;
}

static int prvPumpOne(void)
{
    return prvPumpOneInternal(0);
}

static int prvDrainTracePages(void)
{
    int progressed = 0;

    while (prvPumpOneInternal(1) != 0)
    {
        progressed = 1;
    }

    return progressed;
}

static int prvSendAssertPrelude(const CpAssertDumpNotify_t *notify)
{
    int ret;

    if ((notify->flags & CP_ASSERT_DUMP_F_ASSERT_CMD) != 0u)
    {
        ret = prvUsbTraceSend((const uint8_t *)(uintptr_t)notify->assertCmdAddr, notify->assertCmdLen);
        if (ret != 0)
        {
            return ret;
        }
    }

    if ((notify->flags & CP_ASSERT_DUMP_F_ASSERT_DATA) != 0u)
    {
        ret = prvUsbTraceSend((const uint8_t *)(uintptr_t)notify->assertDataAddr, notify->assertDataLen);
        if (ret != 0)
        {
            return ret;
        }
    }

    s_trace_relay.last_tx_ret = 0;
    return 0;
}

static int prvAssertReadable(uint32_t addr, uint32_t len)
{
    return len != 0u &&
           (((addr >= U560_CP_DRAM_BASE) &&
             (addr - U560_CP_DRAM_BASE < U560_CP_DRAM_SIZE) &&
             (len <= U560_CP_DRAM_SIZE - (addr - U560_CP_DRAM_BASE))) ||
            ((addr >= 0x60200000u) && (addr - 0x60200000u < 0x30000u) &&
             (len <= 0x30000u - (addr - 0x60200000u))));
}

static uint32_t prvReadAssertText(char *dst, uint32_t addr, uint32_t len, int framed)
{
    if (len > 1024u) len = 1024u;
    return (uint32_t)u560_cp_assert_reason_text(dst, 1025u,
             prvAssertReadable(addr, len) ? (const void *)(uintptr_t)addr : NULL, len, framed);
}

static u560_crash_modem_info_t s_assert_modem;

void u560_cplog_trace_relay_cache_assert_version(void)
{
    u560_crash_modem_info_t modem;

    taskENTER_CRITICAL();
    u560_crash_info_read_modem(&modem);
    if ((modem.cp_version[0] != '\0') || (modem.imsi[0] != '\0')) {
        s_assert_modem = modem;
    }
    taskEXIT_CRITICAL();
}

static void prvFormatAssertInfo(char *dst, size_t size, uint32_t seq)
{
    u560_crash_info_t info;

    taskENTER_CRITICAL();
    u560_crash_info_capture(&info);
    if ((info.modem.cp_version[0] == '\0') && (info.modem.imsi[0] == '\0')) {
        info.modem = s_assert_modem;
    }
    s_assert_modem = (u560_crash_modem_info_t){0};
    taskEXIT_CRITICAL();
    if (u560_crash_info_format(dst, size, &info, &seq) < 0) {
        dst[0] = '\0';
    }
}

static int prvAssertEventValid(const cp_assert_event_t *event)
{
    return event->notify.magic == CP_ASSERT_DUMP_NOTIFY_MAGIC &&
           event->notify.version == CP_ASSERT_DUMP_NOTIFY_VERSION &&
           (event->notify.flags & (CP_ASSERT_DUMP_F_ASSERT_CMD | CP_ASSERT_DUMP_F_ASSERT_DATA |
                                  CP_ASSERT_DUMP_F_HAS_PS_DUMP | CP_ASSERT_DUMP_F_HAS_PHY_DUMP |
                                  CP_ASSERT_DUMP_F_SILENT_RESET)) != 0u;
}

static void prvReadAssertEvent(cp_assert_event_t *event)
{
    /* Serialize the AP IRQ counter with the descriptor read. CP publication
     * is checked again after copying the payload, before touching Flash. */
    taskENTER_CRITICAL();
    prvBarrier();
    event->irq_count = s_trace_relay.dump_irq_count;
    event->notify = *prvGetAssertDumpNotify();
    taskEXIT_CRITICAL();
}

static int prvSameAssertEvent(const cp_assert_event_t *a, const cp_assert_event_t *b)
{
    return a->irq_count == b->irq_count &&
           memcmp(&a->notify, &b->notify, sizeof(a->notify)) == 0;
}

static int prvAssertEventSaved(const cp_assert_event_t *event)
{
    int saved;
    taskENTER_CRITICAL();
    saved = s_trace_relay.saved_valid && prvSameAssertEvent(event, &s_trace_relay.saved_event);
    taskEXIT_CRITICAL();
    return saved;
}

/* Returns 1 for a startup version record, 0 for a committed capture, <0 on failure. */
static int prvSaveAssert(const cp_assert_event_t *event, const char *log_info, int deduplicate_retained)
{
    const CpAssertDumpNotify_t *notify = &event->notify;
    cp_assert_event_t current;
    typedef struct {
        uint8_t log[2][32u * 1024u];
        char reason[2][1025];
    } assert_snapshot_t;
    assert_snapshot_t *snapshot;
    u560_cp_assert_file_t files[5];
    unsigned i;
    int ret = -1;
    if (!g_lfs_data_mounted) return ret;
    snapshot = pvPortMalloc(sizeof(*snapshot));
    if (snapshot == NULL) return ret;
    for (i = 0u; i < 2u; ++i) {
        u560_cp_assert_order_pages(snapshot->log[i],
            i ? &g_trcShareBuf.phyLogBuffer[0][0] : &g_trcShareBuf.psLogBuffer[0][0],
            i ? 8u : 12u);
        files[i] = (u560_cp_assert_file_t){snapshot->log[i], sizeof(snapshot->log[i])};
        files[i + 2u].data = snapshot->reason[i];
        files[i + 2u].size = prvReadAssertText(snapshot->reason[i],
            i ? notify->phyLastStringAddr : notify->psLastStringAddr,
            i ? notify->phyLastStringLen : notify->psLastStringLen, 0);
    }
    if (!files[2].size && (notify->flags & CP_ASSERT_DUMP_F_ASSERT_DATA))
        files[2].size = prvReadAssertText(snapshot->reason[0], notify->assertDataAddr, notify->assertDataLen, 1);
    files[4] = (u560_cp_assert_file_t){log_info, (uint32_t)strlen(log_info)};
    prvReadAssertEvent(&current);
    if (prvSameAssertEvent(event, &current)) {
        /* CP startup can retain the old assert flags/sequence while replacing
         * its reason strings with a PHY version banner. Flags alone therefore
         * do not prove a retained crash. A fresh dump IRQ always wins, even if
         * reasons are missing; genuine retained PS/PHY reasons still save. */
        static const char version_prefix[] = "[Phy] phy_version=";
        if (event->irq_count == 0u && !files[2].size &&
            !(notify->flags & CP_ASSERT_DUMP_F_SILENT_RESET) &&
            files[3].size >= sizeof(version_prefix) - 1u &&
            memcmp(files[3].data, version_prefix, sizeof(version_prefix) - 1u) == 0)
            ret = 1;
        else {
            ret = u560_cp_assert_store(files, deduplicate_retained);
        }
    }
    vPortFree(snapshot);
    return ret;
}

static int prvDumpModuMemFromShared(const TrcMemDumpCtrl_t *ctrl, uint16_t memType, uint16_t restart)
{
    TrcDumpHeader_t hdr;
    char dumpStr[128];
    const char *userName[2] = {"phy", " ps"};
    const TrcMemDumpDef_t *desc;
    uint32_t segLenCfg = U560_CPASSERT_DUMP_SEG_LEN;
    uint32_t area_count;
    uint32_t areaIdx;
    int ret = 0;

    if ((ctrl == (const TrcMemDumpCtrl_t *)0) || (memType >= 32u))
    {
        return -1;
    }

    desc = &ctrl->memDesc[memType];
    area_count = desc->areaNum;
    if (area_count > TRCDUMP_MEM_MAX_AREAS)
    {
        area_count = TRCDUMP_MEM_MAX_AREAS;
    }

    if (area_count == 0u)
    {
        return 0;
    }

    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = 0x7e7e7e7eu;
    hdr.absSlot = desc->absSlot;
    hdr.superSfn = (uint32_t)desc->superSfn;
    hdr.mType = (uint8_t)((ctrl->user << 7) | memType);
    hdr.areaNum = (uint8_t)area_count;
    hdr.version = ctrl->version;
    hdr.restart = (uint8_t)restart;
    hdr.msgType = (uint8_t)ctrl->trcId;

    if (segLenCfg == 0u)
    {
        segLenCfg = TRCDUMP_SEGMENT_LEN;
    }

    for (areaIdx = 0; areaIdx < area_count; areaIdx++)
    {
        const uint8_t *pMemBase = desc->areas[areaIdx].pAreaAddr;
        uint32_t dataLen = desc->areas[areaIdx].areaSize;
        const uint32_t totalLen = dataLen;
        uint32_t progressBytes = 0u;
        uint32_t segIdx = 0u;

        if ((pMemBase == (const uint8_t *)0) || (dataLen == 0u))
        {
            continue;
        }

        io_printf("CP dump: %s mem=%x area=%lu bytes=%lu\r\n",
                  userName[(ctrl->user != 0u) ? 1 : 0], (unsigned int)memType,
                  (unsigned long)areaIdx, (unsigned long)dataLen);
        snprintf(dumpStr,
                 sizeof(dumpStr),
                 "[%s]: dump mem %x: area=%d, Base=0x%08lx, len=0x%lx  start\n",
                 userName[(ctrl->user != 0u) ? 1 : 0],
                 (unsigned int)memType,
                 (int)areaIdx,
                 (unsigned long)(uintptr_t)pMemBase,
                 (unsigned long)dataLen);
        ret = prvSendUserString(ctrl->user, dumpStr);
        if (ret != 0)
        {
            return ret;
        }

        hdr.areaIdx = (uint8_t)areaIdx;
        hdr.recordNum = (uint32_t)(uintptr_t)pMemBase;

        while (dataLen != 0u)
        {
            uint32_t segLen = (dataLen > segLenCfg) ? segLenCfg : dataLen;
            uint8_t ctrlFlag = 0x2u;

            if ((segIdx == 0u) && (areaIdx == 0u))
            {
                ctrlFlag |= 0x1u;
            }
            else
            {
                hdr.restart = 0u;
            }

            if (segIdx == 0u || segLen == dataLen)
            {
                snprintf(dumpStr,
                         sizeof(dumpStr),
                         "[%s]: dump mem %x: area=%d, segIdx=%lu\n",
                         userName[(ctrl->user != 0u) ? 1 : 0],
                         (unsigned int)memType,
                         (int)areaIdx,
                         (unsigned long)segIdx);
                ret = prvSendUserString(ctrl->user, dumpStr);
                if (ret != 0)
                {
                    return ret;
                }
            }

            if (segLen == dataLen && (areaIdx + 1u) == area_count)
            {
                ctrlFlag |= 0x4u;
                if (memType == 0x1fu)
                {
                    ctrlFlag |= 0x8u;
                }
            }

            hdr.time = prvTick32();
            hdr.segIdx = (uint16_t)segIdx;
            hdr.ctrlFlag = ctrlFlag;
            hdr.packSize = (uint32_t)sizeof(TrcDumpHeader_t) - 8u + segLen;

            ret = prvSendDumpChunk(&hdr, pMemBase + (segIdx * segLenCfg), segLen);
            if (ret != 0)
            {
                return ret;
            }

            dataLen -= segLen;
            segIdx++;
            progressBytes += segLen;
            if (progressBytes >= 1024u * 1024u || dataLen == 0u) {
                io_printf("CP dump: %s mem=%x %lu/%lu\r\n",
                          userName[(ctrl->user != 0u) ? 1 : 0], (unsigned int)memType,
                          (unsigned long)(totalLen - dataLen), (unsigned long)totalLen);
                progressBytes = 0u;
            }
        }

        snprintf(dumpStr,
                 sizeof(dumpStr),
                 "[%s]: dump mem %x:area%d done\n",
                 userName[(ctrl->user != 0u) ? 1 : 0],
                 (unsigned int)memType,
                 (int)areaIdx);
        ret = prvSendUserString(ctrl->user, dumpStr);
        if (ret != 0)
        {
            return ret;
        }
    }

    return 0;
}

static int prvEmitDumpCtrl(const TrcMemDumpCtrl_t *ctrl)
{
    uint16_t memType;
    uint16_t restart = 1u;

    if (ctrl == (const TrcMemDumpCtrl_t *)0)
    {
        return -1;
    }

    for (memType = 0u; memType < 32u; memType++)
    {
        if ((ctrl->memBitmap & (1u << memType)) != 0u)
        {
            int ret = prvDumpModuMemFromShared(ctrl, memType, restart);
            if (ret != 0)
            {
                return ret;
            }
            restart = 0u;
        }
    }

    return 0;
}

static int prvRunDumpSession(const CpAssertDumpNotify_t *notify)
{
    int ret;
    uint32_t start_tick = prvTick32();

    if ((notify == (const CpAssertDumpNotify_t *)0) ||
        (notify->magic != CP_ASSERT_DUMP_NOTIFY_MAGIC) ||
        (notify->version != CP_ASSERT_DUMP_NOTIFY_VERSION))
    {
        return -1;
    }

    s_trace_relay.dump_active = 1u;
    prvBarrier();
    io_printf("CP dump: START seq=%lu flags=0x%08lx, keep CP Log open\r\n",
              (unsigned long)notify->seq, (unsigned long)notify->flags);

    ret = prvSendAssertPrelude(notify);
    if (ret == 0)
    {
        (void)prvDrainTracePages();
    }

    if ((ret == 0) && ((notify->flags & CP_ASSERT_DUMP_F_HAS_PS_DUMP) != 0u))
    {
        if (notify->psLastStringAddr != 0u)
        {
            ret = prvSendUserString(1u, (const char *)(uintptr_t)notify->psLastStringAddr);
        }
    }

    if ((ret == 0) && ((notify->flags & CP_ASSERT_DUMP_F_HAS_PS_DUMP) != 0u))
    {
        ret = prvEmitDumpCtrl(&g_trcShareBuf.psDumpCtrl);
    }

    if ((ret == 0) &&
        ((notify->flags & CP_ASSERT_DUMP_F_HAS_PHY_DUMP) != 0u) &&
        (notify->phyLastStringAddr != 0u))
    {
        ret = prvSendUserString(0u, (const char *)(uintptr_t)notify->phyLastStringAddr);
    }

    if ((ret == 0) && ((notify->flags & CP_ASSERT_DUMP_F_HAS_PHY_DUMP) != 0u))
    {
        ret = prvEmitDumpCtrl(&g_trcShareBuf.phyDumpCtrl);
    }

    if (ret == 0)
    {
        ret = prvSendUserString(1u, "[ps & phy]: mem dump finished successfully!!\n");
    }

    io_printf("CP dump: %s seq=%lu ret=%d elapsed=%lu ms\r\n",
              ret == 0 ? "DONE" : "FAILED", (unsigned long)notify->seq, ret,
              (unsigned long)((prvTick32() - start_tick) * (uint32_t)portTICK_PERIOD_MS));
    s_trace_relay.dump_active = 0u;
    prvBarrier();
    if (s_trace_relay.task != NULL)
    {
        xTaskNotifyGive(s_trace_relay.task);
    }
    return ret;
}

static BaseType_t prvTraceIrqHandler(uint32_t pending_mask, void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    (void)pending_mask;
    (void)arg;

    s_trace_relay.irq_count++;
    if (s_trace_relay.task != NULL)
    {
        vTaskNotifyGiveFromISR(s_trace_relay.task, &xHigherPriorityTaskWoken);
    }

    return xHigherPriorityTaskWoken;
}

static BaseType_t prvDumpIrqHandler(uint32_t pending_mask, void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    (void)pending_mask;
    (void)arg;

    s_trace_relay.dump_active = 1u;
    s_trace_relay.dump_irq_count++;
    if (s_trace_relay.dump_task != NULL)
    {
        vTaskNotifyGiveFromISR(s_trace_relay.dump_task, &xHigherPriorityTaskWoken);
    }

    return xHigherPriorityTaskWoken;
}

static void prvTraceTask(void *arg)
{
#if (U560_CPLOG_TRACE_POLL_FALLBACK_ENABLE == 1)
    const TickType_t wait_ticks = pdMS_TO_TICKS(U560_CPLOG_TRACE_WAIT_MS);
#else
    const TickType_t wait_ticks = portMAX_DELAY;
#endif

    (void)arg;

    for (;;)
    {
        uint32_t pumped = 0u;
        int progressed = 0;

        TickType_t current_wait = wait_ticks;
        if ((UsbHandleInfo.xUsbLogVCPState == VCP_STATE_OPEN) &&
            (s_trace_relay.usb_enabled != 0u) && (s_trace_relay.dump_active == 0u) &&
            (prvSharedReady() != 0) &&
            ((prvQueueDepth(0u) != 0u) || (prvQueueDepth(1u) != 0u)))
        {
            current_wait = 0u;
        }
        (void)ulTaskNotifyTake(pdTRUE, current_wait);
        s_trace_relay.wake_count++;

        while (prvPumpOne() != 0)
        {
            pumped++;
            progressed = 1;
        }

        if (pumped > s_trace_relay.pumped_per_wake_max)
        {
            s_trace_relay.pumped_per_wake_max = pumped;
        }
        if ((pumped == 0u) &&
            (s_trace_relay.usb_enabled != 0u) &&
            (s_trace_relay.dump_active == 0u) &&
            (prvSharedReady() != 0) &&
            ((prvQueueDepth(0u) != 0u) || (prvQueueDepth(1u) != 0u)))
        {
            /* Work was pending but not a single page went out this wake:
             * the drain is running behind the CP (USB backpressure). */
            s_trace_relay.starve_wake_cnt++;
        }

        /* Back off on failed sends even when polling fallback is disabled. */
        if (progressed == 0)
        {
            vTaskDelay(1u);
        }
    }
}

static void prvDumpTask(void *arg)
{
    char log_info[U560_CRASH_INFO_TEXT_SIZE];
    cp_assert_event_t observed = {0}, replayed = {0};
    int observed_valid = 0, replayed_valid = 0;
    int observed_version_only = 0;
    int deduplicate_retained = 0;
    int history_reported = 0;
    uint32_t save_retry_tick = 0u;
    int save_failed = 0;
    TickType_t wait_ticks = pdMS_TO_TICKS(1000u);
    (void)arg;

    for (;;)
    {
        cp_assert_event_t event, current;
        uint32_t force_replay;
        uint32_t woke = ulTaskNotifyTake(pdTRUE, wait_ticks);
        /* Also poll for descriptors published before IRQ registration or
         * just after an IRQ. No payload copy/Flash write for a saved event. */
        wait_ticks = pdMS_TO_TICKS(1000u);
        s_trace_relay.dump_wake_count++;
        if (!history_reported && g_lfs_data_mounted) {
            u560_cp_assert_store_report();
            history_reported = 1;
        }
        prvReadAssertEvent(&event);
        if (!prvAssertEventValid(&event)) {
            /* Magic/version alone also match normal boot/version records. */
            s_trace_relay.dump_active = 0u;
            s_trace_relay.dump_skip_count++;
            continue;
        }
        if (!observed_valid || !prvSameAssertEvent(&observed, &event)) {
            deduplicate_retained = !observed_valid && event.irq_count == 0u;
            prvFormatAssertInfo(log_info, sizeof(log_info), event.notify.seq);
            observed = event;
            observed_valid = 1;
            save_failed = 0;
            observed_version_only = 0;
        }
        if (observed_version_only) continue;
        if (!prvAssertEventSaved(&event)) {
            s_trace_relay.dump_active = 1u;
            if (!save_failed || (uint32_t)(prvTick32() - save_retry_tick) >= pdMS_TO_TICKS(5000u)) {
                int save_ret = prvSaveAssert(&event, log_info, deduplicate_retained);
                s_trace_relay.last_save_ret = save_ret;
                if (save_ret == 1) {
                    observed_version_only = 1;
                    s_trace_relay.dump_active = 0u;
                    io_printf("CP assert: startup PHY version record ignored (no dump IRQ)\r\n");
                    continue;
                } else if (save_ret == 0) {
                    taskENTER_CRITICAL();
                    s_trace_relay.saved_event = event;
                    s_trace_relay.saved_valid = 1u;
                    s_trace_relay.save_count++;
                    taskEXIT_CRITICAL();
                    save_failed = 0;
                } else {
                    s_trace_relay.save_fail_count++;
                    save_failed = 1;
                    save_retry_tick = prvTick32();
                    io_printf("CP assert: raw log save FAILED ret=%d; retry in 5s\r\n", save_ret);
                }
            }
            if (save_failed) {
                /* Keep the pages frozen. USB replay must not drain/release
                 * the only retained copy while persistence is failing. */
                wait_ticks = pdMS_TO_TICKS(5000u);
                continue;
            }
        }
        prvReadAssertEvent(&current);
        if (!prvSameAssertEvent(&event, &current)) {
            wait_ticks = 1u;
            continue;
        }
        force_replay = s_trace_relay.dump_force_pending;
        if (force_replay != 0u) s_trace_relay.dump_force_pending = force_replay - 1u;
        if (replayed_valid && prvSameAssertEvent(&replayed, &event) && !force_replay) {
            s_trace_relay.dump_active = 0u;
            s_trace_relay.dump_skip_count++;
            continue;
        }
        /* Flash persistence never depends on a CP Log tool being open. */
        if (!ENABLE_U560_USB || woke == 0u || s_trace_relay.usb_enabled == 0u) {
            s_trace_relay.dump_active = 0u;
            continue;
        }
        s_trace_relay.dump_run_count++;
        if (prvRunDumpSession(&event.notify) != 0) {
            s_trace_relay.tx_fail_count++;
        } else {
            replayed = event;
            replayed_valid = 1;
            s_trace_relay.dump_last_seq = event.notify.seq;
        }
    }
}

int u560_cplog_trace_relay_wait_assert_saved(uint32_t timeout_ms)
{
    uint32_t start = prvTick32();
    if (!s_trace_relay.init_done || s_trace_relay.dump_task == NULL) return -1;
    /* Let CP finish publishing the dump descriptor after its monitor event. */
    do {
        cp_assert_event_t event;
        xTaskNotifyGive(s_trace_relay.dump_task);
        vTaskDelay(pdMS_TO_TICKS(20u));
        prvReadAssertEvent(&event);
        /* A retained descriptor saved at AP startup is not evidence that
         * this boot's crash was saved. Its dump IRQ may follow the monitor
         * message. Polling can persist history, but must not authorize a
         * recovery reboot before CP has signalled a fresh dump. */
        if (event.irq_count != 0u && prvAssertEventValid(&event) &&
            prvAssertEventSaved(&event)) return 0;
    } while ((uint32_t)(prvTick32() - start) < pdMS_TO_TICKS(timeout_ms));
    return -1;
}

int u560_cplog_trace_relay_init(void)
{
    int ret;

    if (s_trace_relay.init_done != 0u)
    {
        return 0;
    }

    memset(&s_trace_relay, 0, sizeof(s_trace_relay));
    s_trace_relay.ps_freepages_min = TRC_LOG_BUFFER_PAGE_COUNT;
    s_trace_relay.phy_freepages_min = TRC_LOG_BUFFER_PAGE_COUNT;

    ret = u560_cpcomm_init();
    if (ret != 0)
    {
        io_printf("u560 cplog trace: cpcomm init failed (%d)\r\n", ret);
        return ret;
    }

    if (ENABLE_U560_USB)
    {
        ret = u560_cpcomm_register_handler(U560_CPLOG_TRACE_INT_MASK, prvTraceIrqHandler, NULL);
        if (ret != 0)
        {
            io_printf("u560 cplog trace: irq hook failed (%d)\r\n", ret);
            return ret;
        }
    }

    ret = u560_cpcomm_register_handler(U560_CPASSERT_DUMP_INT_MASK, prvDumpIrqHandler, NULL);
    if (ret != 0)
    {
        io_printf("u560 cplog dump: irq hook failed (%d)\r\n", ret);
        return ret;
    }

    if (ENABLE_U560_USB && xTaskCreate(prvTraceTask,
                    "cp_log",
                    U560_CPLOG_TRACE_TASK_STACK,
                    NULL,
                    U560_CPLOG_TRACE_TASK_PRIO,
                    &s_trace_relay.task) != pdPASS)
    {
        io_printf("u560 cplog trace: task create failed\r\n");
        return -1;
    }

    if (xTaskCreate(prvDumpTask,
                    "cp_dump",
                    U560_CPLOG_TRACE_TASK_STACK,
                    NULL,
                    U560_CPLOG_DUMP_TASK_PRIO,
                    &s_trace_relay.dump_task) != pdPASS)
    {
        io_printf("u560 cplog dump: task create failed\r\n");
        return -1;
    }

    s_trace_relay.init_done = 1u;
    io_printf("u560 cplog trace: relay ready mask=0x%08lx dump=0x%08lx share=0x%08lx size=0x%08lx\r\n",
              ENABLE_U560_USB ? (unsigned long)U560_CPLOG_TRACE_INT_MASK : 0UL,
              (unsigned long)U560_CPASSERT_DUMP_INT_MASK,
              (unsigned long)U560_TRACE_SHARE_BASE,
              (unsigned long)U560_TRACE_SHARE_SIZE);
    return 0;
}

int u560_cplog_trace_relay_get_diag(u560_cplog_trace_relay_diag_t *diag)
{
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();

    if (diag == (u560_cplog_trace_relay_diag_t *)0)
    {
        return -1;
    }

    memset(diag, 0, sizeof(*diag));
    diag->started = s_trace_relay.init_done;
    diag->usb_enabled = s_trace_relay.usb_enabled;
    diag->usb_init_state = (uint32_t)UsbHandleInfo.xUsbInitState;
    diag->vcp_state = (uint32_t)UsbHandleInfo.xUsbLogVCPState;
    diag->irq_count = s_trace_relay.irq_count;
    diag->wake_count = s_trace_relay.wake_count;
    diag->tx_count = s_trace_relay.tx_count;
    diag->tx_fail_count = s_trace_relay.tx_fail_count;
    diag->drop_count = s_trace_relay.drop_count;
    diag->last_tx_ret = s_trace_relay.last_tx_ret;
    diag->dump_active = s_trace_relay.dump_active;
    diag->dump_irq_count = s_trace_relay.dump_irq_count;
    diag->dump_wake_count = s_trace_relay.dump_wake_count;
    diag->dump_run_count = s_trace_relay.dump_run_count;
    diag->dump_skip_count = s_trace_relay.dump_skip_count;
    diag->dump_last_seq = s_trace_relay.dump_last_seq;
    diag->dump_request_count = s_trace_relay.dump_request_count;
    diag->dump_force_pending = s_trace_relay.dump_force_pending;
    taskENTER_CRITICAL();
    diag->saved_valid = s_trace_relay.saved_valid;
    diag->saved_seq = s_trace_relay.saved_event.notify.seq;
    diag->saved_irq_count = s_trace_relay.saved_event.irq_count;
    diag->save_count = s_trace_relay.save_count;
    diag->save_fail_count = s_trace_relay.save_fail_count;
    diag->last_save_ret = s_trace_relay.last_save_ret;
    taskEXIT_CRITICAL();
    diag->ps_req_count = g_trcHandleInfo.trcPsReqCnt;
    diag->phy_req_count = g_trcHandleInfo.trcPhyReqCnt;
    diag->usb_done_count = g_trcHandleInfo.trcUsbDoneCnt;

    diag->tx_bytes = s_trace_relay.tx_bytes;
    diag->tx_max_ms = s_trace_relay.tx_max_ticks * (uint32_t)portTICK_PERIOD_MS;
    diag->tx_slow_cnt = s_trace_relay.tx_slow_cnt;
    diag->tx_ret_closed_cnt = s_trace_relay.tx_ret_closed_cnt;
    diag->tx_ret_busy_cnt = s_trace_relay.tx_ret_busy_cnt;
    diag->tx_ret_eperr_cnt = s_trace_relay.tx_ret_eperr_cnt;
    diag->tx_ret_timeout_cnt = s_trace_relay.tx_ret_timeout_cnt;
    diag->tx_ret_owner_cnt = s_trace_relay.tx_ret_owner_cnt;
    diag->ps_qdepth_max = s_trace_relay.ps_qdepth_max;
    diag->phy_qdepth_max = s_trace_relay.phy_qdepth_max;
    diag->ps_freepages_min = s_trace_relay.ps_freepages_min;
    diag->phy_freepages_min = s_trace_relay.phy_freepages_min;
    diag->pending_bytes_max = s_trace_relay.pending_bytes_max;
    diag->starve_wake_cnt = s_trace_relay.starve_wake_cnt;
    diag->pumped_per_wake_max = s_trace_relay.pumped_per_wake_max;

    if (prvSharedReady() != 0)
    {
        const volatile PAGE_RECORD_INFO *ps_rec = &g_trcShareBuf.trcPageBufCtrl[0].pageRecordInfo;
        const volatile PAGE_RECORD_INFO *phy_rec = &g_trcShareBuf.trcPageBufCtrl[1].pageRecordInfo;

        diag->ps_free_pages = prvFreePageCount(0u);
        diag->phy_free_pages = prvFreePageCount(1u);
        diag->ps_qdepth = prvQueueDepth(0u);
        diag->phy_qdepth = prvQueueDepth(1u);
        diag->cp_ps_lost_count = ps_rec->trcLostCnt;
        diag->cp_ps_snderr_count = ps_rec->trcSndErrCnt;
        diag->cp_phy_lost_count = phy_rec->trcLostCnt;
        diag->cp_phy_snderr_count = phy_rec->trcSndErrCnt;
        diag->cp_ps_irq_count = ps_rec->intrCnt;
        diag->cp_phy_irq_count = phy_rec->intrCnt;
    }

    {
        /* Deltas since the previous get_diag call: production rate (cp_req)
         * versus drain rate (tx pages/bytes) over a known window, plus the
         * loss delta — the core evidence for the burst-loss analysis. */
        uint32_t now_tick = prvTick32();
        uint32_t cp_lost_total = diag->cp_ps_lost_count + diag->cp_phy_lost_count;

        if (s_diag_window_prev.valid != 0u)
        {
            diag->win_ms = now_tick - s_diag_window_prev.tick;
            diag->win_tx_pages = s_trace_relay.tx_count - s_diag_window_prev.tx_count;
            diag->win_tx_bytes = s_trace_relay.tx_bytes - s_diag_window_prev.tx_bytes;
            diag->win_irq = s_trace_relay.irq_count - s_diag_window_prev.irq_count;
            diag->win_wake = s_trace_relay.wake_count - s_diag_window_prev.wake_count;
            diag->win_cp_requests = (g_trcHandleInfo.trcPsReqCnt - s_diag_window_prev.ps_req) +
                                    (g_trcHandleInfo.trcPhyReqCnt - s_diag_window_prev.phy_req);
            diag->win_cp_lost = cp_lost_total -
                                (s_diag_window_prev.ps_lost + s_diag_window_prev.phy_lost);
        }

        s_diag_window_prev.valid = 1u;
        s_diag_window_prev.tick = now_tick;
        s_diag_window_prev.tx_count = s_trace_relay.tx_count;
        s_diag_window_prev.tx_bytes = s_trace_relay.tx_bytes;
        s_diag_window_prev.irq_count = s_trace_relay.irq_count;
        s_diag_window_prev.wake_count = s_trace_relay.wake_count;
        s_diag_window_prev.ps_req = g_trcHandleInfo.trcPsReqCnt;
        s_diag_window_prev.phy_req = g_trcHandleInfo.trcPhyReqCnt;
        s_diag_window_prev.ps_lost = diag->cp_ps_lost_count;
        s_diag_window_prev.phy_lost = diag->cp_phy_lost_count;
    }

    {
        const CpAssertDumpNotify_t *notify = prvGetAssertDumpNotify();

        diag->dump_notify_valid =
            ((notify->magic == CP_ASSERT_DUMP_NOTIFY_MAGIC) &&
             (notify->version == CP_ASSERT_DUMP_NOTIFY_VERSION)) ? 1u : 0u;
        diag->dump_notify_seq = notify->seq;
        diag->dump_notify_flags = notify->flags;
    }

    if (chipMemShrCtrPtr != (volatile chip_common_mem_share_ctl_t *)0)
    {
        diag->usb_owner = chip_is_ap_usb_owner((const chip_common_mem_share_ctl_t *)chipMemShrCtrPtr) ? 2u : 0u;
        diag->ap_start = chipMemShrCtrPtr->ap_start;
        diag->ap_useusb = chipMemShrCtrPtr->ap_useusb;
        diag->cp2ap_trace_notify_cnt =
            (uint32_t)chipMemShrCtrPtr->aux_vec[CHIP_CP2AP_TRACE_NOTIFY_CNT_AUX_INDEX];
        diag->cp2ap_dump_notify_cnt =
            (uint32_t)chipMemShrCtrPtr->aux_vec[CHIP_CP2AP_DUMP_NOTIFY_CNT_AUX_INDEX];
    }

    return 0;
}

int u560_cplog_trace_relay_request_dump_replay(void)
{
    const CpAssertDumpNotify_t *notify;

    if ((s_trace_relay.init_done == 0u) || (s_trace_relay.dump_task == NULL))
    {
        return -1;
    }

    notify = prvGetAssertDumpNotify();
    if ((notify->magic != CP_ASSERT_DUMP_NOTIFY_MAGIC) ||
        (notify->version != CP_ASSERT_DUMP_NOTIFY_VERSION))
    {
        return -2;
    }

    if ((UsbInstance.PrivateData == 0) ||
        (UsbHandleInfo.xUsbLogVCPState != VCP_STATE_OPEN))
    {
        return -3;
    }

    if (u560_usb_trace_vcp_mode_get() != U560_USB_TRACE_VCP_MODE_CPLOG)
    {
        return -4;
    }

    if ((s_trace_relay.dump_active != 0u) || (s_trace_relay.tx_busy != 0u))
    {
        return -5;
    }

    s_trace_relay.dump_request_count++;
    if (notify->seq == s_trace_relay.dump_last_seq)
    {
        s_trace_relay.dump_force_pending++;
    }
    prvBarrier();
    xTaskNotifyGive(s_trace_relay.dump_task);

    return 0;
}

void u560_cplog_trace_relay_set_ap_usb_enabled(int enabled)
{
    taskENTER_CRITICAL();
    prvSyncApUsbShareState(enabled, (s_cplog_open != 0u) ? 1 : 0);
    s_trace_relay.usb_enabled = (enabled != 0) ? 1u : 0u;
    prvBarrier();
    if (enabled && s_cplog_open)
    {
        /* The host may have opened the port before the relay was ready. */
        u560_cpcomm_raise(U560_LOGTOOL_CP_IPC_INT_MASK);
    }
    taskEXIT_CRITICAL();
    if ((s_trace_relay.task != NULL) && (enabled != 0))
    {
        xTaskNotifyGive(s_trace_relay.task);
    }
}

void u560_cplog_trace_relay_set_ap_usb_log_open(int open)
{
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();
    s_cplog_open = (open != 0) ? 1u : 0u;

    if ((chipMemShrCtrPtr != (volatile chip_common_mem_share_ctl_t *)0) &&
        (chipMemShrCtrPtr->ap_start == 1) &&
        (chipMemShrCtrPtr->ap_useusb > CHIP_AP_USB_DISABLED))
    {
        chipMemShrCtrPtr->ap_useusb = (int16_t)((open != 0) ? CHIP_AP_USB_LOG_OPEN : CHIP_AP_USB_ENABLED);
        prvBarrier();
    }

    if ((s_trace_relay.task != NULL) && (open != 0))
    {
        xTaskNotifyGive(s_trace_relay.task);
    }
}

void u560_cplog_trace_relay_set_ap_usb_log_open_from_isr(int open)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();
    s_cplog_open = (open != 0) ? 1u : 0u;

    if ((chipMemShrCtrPtr != (volatile chip_common_mem_share_ctl_t *)0) &&
        (chipMemShrCtrPtr->ap_start == 1) &&
        (chipMemShrCtrPtr->ap_useusb > CHIP_AP_USB_DISABLED))
    {
        chipMemShrCtrPtr->ap_useusb = (int16_t)((open != 0) ? CHIP_AP_USB_LOG_OPEN : CHIP_AP_USB_ENABLED);
        prvBarrier();
    }
    if ((s_trace_relay.task != NULL) && (open != 0))
    {
        vTaskNotifyGiveFromISR(s_trace_relay.task, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

void u560_cplog_trace_relay_on_usb_disconnect(int from_isr)
{
    /* Called after endpoint DMA has stopped. Keep the cancelled page queued. */
    UsbHandleInfo.xUsbLogVCPState = VCP_STATE_CLOSE;
    if (from_isr)
    {
        u560_cplog_trace_relay_set_ap_usb_log_open_from_isr(0);
    }
    else
    {
        u560_cplog_trace_relay_set_ap_usb_log_open(0);
    }
    if (UsbHandleInfo.pUsbTransDoneCb == prvTraceTxDone)
    {
        (void)prvTraceTxDone(UsbHandleInfo.pPara, USB_NULL_MODE, from_isr);
    }
}

#else

int u560_cplog_trace_relay_wait_assert_saved(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return -1;
}

int u560_cplog_trace_relay_init(void)
{
    return 0;
}

void u560_cplog_trace_relay_set_ap_usb_enabled(int enabled)
{
    (void)enabled;
}

void u560_cplog_trace_relay_set_ap_usb_log_open(int open)
{
    (void)open;
}

void u560_cplog_trace_relay_set_ap_usb_log_open_from_isr(int open)
{
    (void)open;
}

void u560_cplog_trace_relay_on_usb_disconnect(int from_isr)
{
    (void)from_isr;
}

int u560_cplog_trace_relay_request_dump_replay(void)
{
    return -1;
}

int u560_cplog_trace_relay_get_diag(u560_cplog_trace_relay_diag_t *diag)
{
    (void)diag;
    return -1;
}

#endif
