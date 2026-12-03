/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_apdiag_bridge.c
Description : AP diagnostic message forwarding over AMP.
History:
***************************************************************************/

#include "u560_apdiag_bridge.h"

#include <string.h>

#include "FreeRTOS.h"
#include "core_ca.h"
#include "mem_share.h"
#include "semphr.h"
#include "task.h"
#include "u560_addr.h"
#include "virtio_amp_ctrl.h"

static volatile u560_apdiag_payload_header_t *const g_apdiag_shm =
    (volatile u560_apdiag_payload_header_t *)(uintptr_t)U560_APDIAG_CP_SHAREMEM_BASE;
static SemaphoreHandle_t g_apdiag_lock;
static uint32_t g_apdiag_next_seq = 1U;
/* Reject a late CP response before it can reach the USB transaction owner. */
static volatile uint32_t g_apdiag_expected_seq;
static u560_apdiag_response_callback_t g_apdiag_response_cb;
static void *g_apdiag_response_ctx;

static int prvApdiagShmValid(void)
{
    return (g_apdiag_shm->magic == U560_APDIAG_PAYLOAD_MAGIC) &&
           (g_apdiag_shm->version == U560_APDIAG_PAYLOAD_VERSION) &&
           (g_apdiag_shm->header_len >= U560_APDIAG_HEADER_SIZE) &&
           (g_apdiag_shm->total_size == U560_APDIAG_PAYLOAD_TOTAL_SIZE) &&
           (g_apdiag_shm->req_offset == U560_APDIAG_REQ_OFFSET) &&
           (g_apdiag_shm->req_size == U560_APDIAG_REQ_SIZE) &&
           (g_apdiag_shm->resp_offset == U560_APDIAG_RESP_OFFSET) &&
           (g_apdiag_shm->resp_size == U560_APDIAG_RESP_SIZE);
}

static void prvApdiagResponse(const struct amp_ctrl_msg *msg, void *ctx)
{
    u560_apdiag_response_callback_t cb;
    void *cb_ctx;
    uint32_t status;

    (void)ctx;

    if ((msg == NULL) || (msg->evt_type != AMP_APDIAG_EVT_RESP) ||
        (msg->core_id != AMP_APDIAG_BODY_REF) ||
        (msg->apdiag_ref.opcode != U560_APDIAG_OP_PACKET) ||
        (msg->apdiag_ref.data_off != U560_APDIAG_RESP_OFFSET) ||
        (msg->apdiag_ref.data_len > U560_APDIAG_MAX_PACKET) ||
        (msg->apdiag_ref.seq == 0U) || (g_apdiag_lock == NULL) ||
        (prvApdiagShmValid() == 0)) {
        return;
    }

    /* Serialize sequence fencing with send/cancel and never invoke user code locked. */
    if (xSemaphoreTake(g_apdiag_lock, portMAX_DELAY) != pdTRUE) {
        return;
    }
    if (msg->apdiag_ref.seq != g_apdiag_expected_seq) {
        xSemaphoreGive(g_apdiag_lock);
        return;
    }

    /* One APDiag request has exactly one matching response. */
    g_apdiag_expected_seq = 0U;

    cb = g_apdiag_response_cb;
    cb_ctx = g_apdiag_response_ctx;
    xSemaphoreGive(g_apdiag_lock);
    if (cb == NULL) {
        return;
    }

    /* CP publishes response payload before its async descriptor and doorbell. */
    __DSB();
    status = msg->apdiag_ref.flags;
    cb((const void *)(uintptr_t)(U560_APDIAG_CP_SHAREMEM_BASE + U560_APDIAG_RESP_OFFSET),
       msg->apdiag_ref.data_len,
       msg->apdiag_ref.seq,
       status,
       cb_ctx);
}

int u560_apdiag_bridge_init(void)
{
    if (g_apdiag_lock != NULL) {
        return 0;
    }

    g_apdiag_lock = xSemaphoreCreateMutex();
    if (g_apdiag_lock == NULL) {
        return -pdFREERTOS_ERRNO_ENOMEM;
    }

    /*
     * Reset the AP-owned request state fields. After a warm reboot the
     * shared SRAM may still hold a request stuck in CP_OWNED (e.g. a CP
     * request that was never released), which would permanently block the
     * channel. The CP only re-initializes the whole header when the magic
     * is invalid, so the AP must clear these fields on every boot, mirroring
     * the amp_ctrl_init() ring-index reset.
     */
    g_apdiag_shm->req_state = U560_APDIAG_REQ_FREE;
    g_apdiag_shm->req_seq = 0U;
    __DSB();

    amp_ctrl_register_apdiag_callback(prvApdiagResponse, NULL);
    return 0;
}

int u560_apdiag_bridge_is_ready(void)
{
    return (prvApdiagShmValid() != 0) ? 1 : 0;
}

void u560_apdiag_bridge_register_response_callback(u560_apdiag_response_callback_t cb,
                                                    void *ctx)
{
    taskENTER_CRITICAL();
    g_apdiag_response_cb = cb;
    g_apdiag_response_ctx = ctx;
    taskEXIT_CRITICAL();
}

int u560_apdiag_bridge_send(const void *packet, size_t packet_len, uint32_t *seq_out)
{
    struct amp_ctrl_msg msg = {0};
    uint32_t seq;
    int rc;

    if ((packet == NULL) || (packet_len == 0U) ||
        (packet_len > U560_APDIAG_MAX_PACKET)) {
        return -pdFREERTOS_ERRNO_EINVAL;
    }
    if (g_apdiag_lock == NULL) {
        return -pdFREERTOS_ERRNO_ENODEV;
    }
    if (chip_is_ap_usb_owner(getChipCommonMemShrCtrl()) == 0) {
        return -pdFREERTOS_ERRNO_EACCES;
    }

    if (xSemaphoreTake(g_apdiag_lock, portMAX_DELAY) != pdTRUE) {
        return -pdFREERTOS_ERRNO_EBUSY;
    }

    if (prvApdiagShmValid() == 0) {
        xSemaphoreGive(g_apdiag_lock);
        return -pdFREERTOS_ERRNO_ENODEV;
    }
    if (g_apdiag_shm->req_state != U560_APDIAG_REQ_FREE) {
        xSemaphoreGive(g_apdiag_lock);
        return -pdFREERTOS_ERRNO_EBUSY;
    }
    if (g_apdiag_expected_seq != 0U) {
        xSemaphoreGive(g_apdiag_lock);
        return -pdFREERTOS_ERRNO_EBUSY;
    }

    seq = g_apdiag_next_seq++;
    if (seq == 0U) {
        seq = g_apdiag_next_seq++;
    }

    memcpy((void *)(uintptr_t)(U560_APDIAG_CP_SHAREMEM_BASE + U560_APDIAG_REQ_OFFSET),
           packet,
           packet_len);
    __DSB();
    g_apdiag_shm->req_seq = seq;
    __DSB();
    g_apdiag_shm->req_state = U560_APDIAG_REQ_READY;
    __DSB();

    msg.cmd = AMP_CTRL_CMD_APDIAG;
    msg.core_id = AMP_APDIAG_BODY_REF;
    msg.evt_type = AMP_APDIAG_EVT_REQ;
    msg.apdiag_ref.opcode = U560_APDIAG_OP_PACKET;
    msg.apdiag_ref.seq = seq;
    msg.apdiag_ref.data_off = U560_APDIAG_REQ_OFFSET;
    msg.apdiag_ref.data_len = (uint32_t)packet_len;
    msg.apdiag_ref.data_crc = 0U;
    msg.apdiag_ref.flags = 0U;

    /* Must be visible before CP can observe the request doorbell. */
    g_apdiag_expected_seq = seq;
    __DSB();
    rc = amp_ctrl_send_a7_async_msg(&msg);
    if ((rc != 0) && (g_apdiag_shm->req_seq == seq) &&
        (g_apdiag_shm->req_state == U560_APDIAG_REQ_READY)) {
        g_apdiag_shm->req_state = U560_APDIAG_REQ_FREE;
        __DSB();
    }
    if (rc != 0) {
        g_apdiag_expected_seq = 0U;
    }
    xSemaphoreGive(g_apdiag_lock);
    if ((rc == 0) && (seq_out != NULL)) {
        *seq_out = seq;
    }
    return rc;
}

void u560_apdiag_bridge_cancel_response(uint32_t seq)
{
    if ((seq == 0U) || (g_apdiag_lock == NULL)) {
        return;
    }

    if (xSemaphoreTake(g_apdiag_lock, portMAX_DELAY) != pdTRUE) {
        return;
    }
    if (g_apdiag_expected_seq == seq) {
        g_apdiag_expected_seq = 0U;
        __DSB();
    }
    xSemaphoreGive(g_apdiag_lock);
}

void u560_apdiag_bridge_cancel_response_from_isr(uint32_t seq)
{
    uint32_t saved_interrupt_mask;

    if (seq == 0U) {
        return;
    }

    saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
    if (g_apdiag_expected_seq == seq) {
        g_apdiag_expected_seq = 0U;
        __DSB();
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
}
