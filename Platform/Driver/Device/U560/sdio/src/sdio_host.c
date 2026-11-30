/***************************** Include Files *********************************/
#include "sdio_drv.h"
#include "u560_addr.h"
#include "dw_clk.h"
#include "bsp_cache.h"
#include "uni_netbuf.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "sd.h"

/************************** Constant Definitions *****************************/
#ifndef CONFIG_SDIO_TC_SEM_WAIT
#define CONFIG_SDIO_TC_SEM_WAIT 1
#endif

#ifndef CONFIG_SDIO_IRQ_WAIT_PRIORITY_BOOST
#define CONFIG_SDIO_IRQ_WAIT_PRIORITY_BOOST 1
#endif

#ifndef CONFIG_SDIO_IRQ_WAIT_TRACE
#define CONFIG_SDIO_IRQ_WAIT_TRACE 1
#endif

#define SDIO_TUNING_CMD_TIMEOUT_US 200000U

#define SDIO_CMD_ERROR_INTR_MASK		\
	(SDIO_INTR_ERR_CT_MASK | SDIO_INTR_ERR_CCRC_MASK | \
	 SDIO_INTR_ERR_CEB_MASK | SDIO_INTR_ERR_CI_MASK)
#define SDIO_DATA_ERROR_INTR_MASK	\
	(SDIO_ERROR_INTR_ALL_MASK & ~SDIO_CMD_ERROR_INTR_MASK)

/*
 * u560 fix: serialize all controller-level command transactions.
 *
 * Background: log_12 showed CMD52 (Cmd=0x3400) periodically returning fail3
 * with err=0x0000, norm=0x0100 (only CARD_INT). Multiple AIC tasks
 * (fhost_tx, fhost_rx, card_int, cli, wpa) can invoke Sdio_Drv_CmdTransfer
 * concurrently; the second caller's SetupCmd writes NORM_INTR_ALL_MASK
 * to NORM_INTR_STS which W1Cs the CC bit the first caller is still
 * waiting on, producing a spurious timeout.
 *
 * The lock is created lazily on first call. We use a FreeRTOS native
 * recursive mutex (not the AIC rtos wrapper) so it survives
 * aic_wifi_deinit() / aic_driver_reboot() without being deleted.
 */
static SemaphoreHandle_t s_sdio_xfer_lock = NULL;

#if CONFIG_SDIO_TC_SEM_WAIT
typedef struct {
        SemaphoreHandle_t semaphore;
        SdioDrvIns *instance;
        volatile SdioDrvIns *active;
        volatile uint16_t pending_events;
        uint16_t norm_sig_en;
        uint16_t err_sig_en;
        uint16_t norm_mask;
        uint16_t err_mask;
        uint8_t ready;
} SdioTransferIrqState;

static SdioTransferIrqState s_sdio_transfer_irq[U560_SDIO_NUM_INSTANCES];
extern volatile uint32_t ulPortInterruptNesting;

static SdioTransferIrqState *Sdio_Drv_IrqStateOf(SdioDrvIns *InstancePtr)
{
        uint32_t idx = InstancePtr->Config.DeviceId;

        if (idx >= U560_SDIO_NUM_INSTANCES) {
                idx = 0U;
        }
        return &s_sdio_transfer_irq[idx];
}
#endif

static inline void Sdio_XferLock_Acquire(void)
{
	SemaphoreHandle_t lock = s_sdio_xfer_lock;
	if (lock == NULL) {
		/* First-time creation. We may race here on first ever call but
		 * AIC bring-up serializes init via wifi_init_task, so single-
		 * producer at this point. */
		lock = xSemaphoreCreateRecursiveMutex();
		if (lock == NULL) {
			return; /* OOM at boot: degrade to original behaviour */
		}
		s_sdio_xfer_lock = lock;
	}
	(void)xSemaphoreTakeRecursive(lock, portMAX_DELAY);
}

static inline void Sdio_XferLock_Release(void)
{
        if (s_sdio_xfer_lock != NULL) {
                (void)xSemaphoreGiveRecursive(s_sdio_xfer_lock);
        }
}

typedef struct {
        volatile uint32_t base;
        uint32_t on_cnt;
        uint32_t off_cnt;
        uint32_t skip_busy_cnt;
        TickType_t last_close_tick;
       
        uint32_t win_total_ms;
        uint32_t win_min_ms;
        uint32_t win_max_ms;
        uint32_t win_cnt;

        uint32_t hist_total_ms;
        uint32_t hist_min_ms;
        uint32_t hist_max_ms;
        TickType_t last_stats_tick;
} SdioClkGateState;

#define SDIO_CLKGATE_STATS_PERIOD_MS 50000U

static SdioClkGateState s_sdio_clk_gate;

static int Sdio_Drv_ClkGateMatch(SdioDrvIns *InstancePtr)
{
        return (s_sdio_clk_gate.base != 0U) &&
               (InstancePtr->Config.BaseAddress == s_sdio_clk_gate.base);
}

static void Sdio_Drv_ClkGateAcquire(SdioDrvIns *InstancePtr)
{
        uint32_t base;
        uint16_t reg;
        int stats_due = 0;

        if (!Sdio_Drv_ClkGateMatch(InstancePtr)) {
                return;
        }

        base = InstancePtr->Config.BaseAddress;
        taskENTER_CRITICAL();
        {
                reg = Sdio_ReadReg16(base, SDIO_CLK_CTRL_OFFSET);
                if ((reg & SDIO_CC_SD_CLK_EN_MASK) == 0U) {
                        uint32_t now = (uint32_t)xTaskGetTickCount();
                        uint32_t off_ms = (uint32_t)((now -
                                s_sdio_clk_gate.last_close_tick) *
                                portTICK_PERIOD_MS);

                        s_sdio_clk_gate.win_total_ms += off_ms;
                        s_sdio_clk_gate.win_cnt++;
                        if (off_ms < s_sdio_clk_gate.win_min_ms) {
                                s_sdio_clk_gate.win_min_ms = off_ms;
                        }
                        if (off_ms > s_sdio_clk_gate.win_max_ms) {
                                s_sdio_clk_gate.win_max_ms = off_ms;
                        }

                        s_sdio_clk_gate.hist_total_ms += off_ms;
                        if (off_ms < s_sdio_clk_gate.hist_min_ms) {
                                s_sdio_clk_gate.hist_min_ms = off_ms;
                        }
                        if (off_ms > s_sdio_clk_gate.hist_max_ms) {
                                s_sdio_clk_gate.hist_max_ms = off_ms;
                        }

                        reg |= (uint16_t)SDIO_CC_SD_CLK_EN_MASK;
                        Sdio_WriteReg16(base, SDIO_CLK_CTRL_OFFSET, reg);
                        s_sdio_clk_gate.on_cnt++;
                        if (((uint32_t)(now - s_sdio_clk_gate.last_stats_tick) *
                             portTICK_PERIOD_MS) >=
                            SDIO_CLKGATE_STATS_PERIOD_MS) {
                                stats_due = 1;
                        }
                }
        }
        taskEXIT_CRITICAL();

        if (stats_due != 0) {
                uint32_t win_avg = s_sdio_clk_gate.win_cnt ?
                        s_sdio_clk_gate.win_total_ms /
                        s_sdio_clk_gate.win_cnt : 0U;
                uint32_t hist_avg = s_sdio_clk_gate.off_cnt ?
                        s_sdio_clk_gate.hist_total_ms /
                        s_sdio_clk_gate.off_cnt : 0U;

                io_printf("[clk-gate] stats: on=%lu off=%lu skip_busy=%lu "
                          "win_ms avg=%lu min=%lu max=%lu (n=%lu) "
                          "hist_ms avg=%lu min=%lu max=%lu\r\n",
                          (unsigned long)s_sdio_clk_gate.on_cnt,
                          (unsigned long)s_sdio_clk_gate.off_cnt,
                          (unsigned long)s_sdio_clk_gate.skip_busy_cnt,
                          (unsigned long)win_avg,
                          (unsigned long)s_sdio_clk_gate.win_min_ms,
                          (unsigned long)s_sdio_clk_gate.win_max_ms,
                          (unsigned long)s_sdio_clk_gate.win_cnt,
                          (unsigned long)hist_avg,
                          (unsigned long)s_sdio_clk_gate.hist_min_ms,
                          (unsigned long)s_sdio_clk_gate.hist_max_ms);

                taskENTER_CRITICAL();
                {
                        s_sdio_clk_gate.win_total_ms = 0U;
                        s_sdio_clk_gate.win_min_ms = 0xFFFFFFFFU;
                        s_sdio_clk_gate.win_max_ms = 0U;
                        s_sdio_clk_gate.win_cnt = 0U;
                        s_sdio_clk_gate.last_stats_tick = xTaskGetTickCount();
                }
                taskEXIT_CRITICAL();
        }
}

static void Sdio_Drv_ClkGateRelease(SdioDrvIns *InstancePtr)
{
        uint32_t base;
        uint32_t psr;
        uint16_t reg;
        uint32_t busy_psr = 0;
        int busy_print = 0;

        if (!Sdio_Drv_ClkGateMatch(InstancePtr)) {
                return;
        }

        base = InstancePtr->Config.BaseAddress;
        taskENTER_CRITICAL();
        {
                psr = Sdio_ReadReg(base, SDIO_PRES_STATE_OFFSET);
                if ((psr & (SDIO_PSR_INHIBIT_CMD_MASK |
                            SDIO_PSR_INHIBIT_DAT_MASK |
                            SDIO_PSR_DAT_ACTIVE_MASK)) != 0U) {
                        s_sdio_clk_gate.skip_busy_cnt++;
                        busy_psr = psr;
                        if ((s_sdio_clk_gate.skip_busy_cnt % 100U) == 0U) {
                                busy_print = 1;
                        }
                } else {
                        reg = Sdio_ReadReg16(base, SDIO_CLK_CTRL_OFFSET);
                        if ((reg & SDIO_CC_SD_CLK_EN_MASK) != 0U) {
                                reg &= (uint16_t)~SDIO_CC_SD_CLK_EN_MASK;
                                Sdio_WriteReg16(base, SDIO_CLK_CTRL_OFFSET,
                                                reg);
                                s_sdio_clk_gate.off_cnt++;
                                s_sdio_clk_gate.last_close_tick =
                                        xTaskGetTickCount();
                        }
                }
        }
        taskEXIT_CRITICAL();

        if (busy_print != 0) {
                io_printf("[clk-gate] close skipped, bus busy psr=0x%08lx "
                          "(on=%lu off=%lu)\r\n",
                          (unsigned long)busy_psr,
                          (unsigned long)s_sdio_clk_gate.on_cnt,
                          (unsigned long)s_sdio_clk_gate.off_cnt);
        }
}

void Sdio_Drv_SetSdClkGate(SdioDrvIns *InstancePtr, uint32_t Enable)
{
        if (InstancePtr == NULL) {
                return;
        }

        if (Enable != 0U) {
                uint16_t reg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                                              SDIO_CLK_CTRL_OFFSET);
                /* SDCLK must be running when the gate is armed. */
                if ((reg & SDIO_CC_SD_CLK_EN_MASK) == 0U) {
                        reg |= (uint16_t)SDIO_CC_SD_CLK_EN_MASK;
                        Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
                                        SDIO_CLK_CTRL_OFFSET, reg);
                }
                s_sdio_clk_gate.base = InstancePtr->Config.BaseAddress;
                s_sdio_clk_gate.on_cnt = 0U;
                s_sdio_clk_gate.off_cnt = 0U;
                s_sdio_clk_gate.skip_busy_cnt = 0U;
                s_sdio_clk_gate.last_close_tick = xTaskGetTickCount();
                s_sdio_clk_gate.win_total_ms = 0U;
                s_sdio_clk_gate.win_min_ms = 0xFFFFFFFFU;
                s_sdio_clk_gate.win_max_ms = 0U;
                s_sdio_clk_gate.win_cnt = 0U;
                s_sdio_clk_gate.hist_total_ms = 0U;
                s_sdio_clk_gate.hist_min_ms = 0xFFFFFFFFU;
                s_sdio_clk_gate.hist_max_ms = 0U;
                s_sdio_clk_gate.last_stats_tick = xTaskGetTickCount();
                io_printf("[clk-gate] armed: base=0x%08lx SDCLK gating ON\r\n",
                          (unsigned long)s_sdio_clk_gate.base);
        } else if (s_sdio_clk_gate.base ==
                   InstancePtr->Config.BaseAddress) {
                uint16_t reg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                                              SDIO_CLK_CTRL_OFFSET);
                reg |= (uint16_t)SDIO_CC_SD_CLK_EN_MASK;
                Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
                                SDIO_CLK_CTRL_OFFSET, reg);
                io_printf("[clk-gate] disarmed: on=%lu off=%lu skip_busy=%lu "
                          "hist_ms avg=%lu min=%lu max=%lu\r\n",
                          (unsigned long)s_sdio_clk_gate.on_cnt,
                          (unsigned long)s_sdio_clk_gate.off_cnt,
                          (unsigned long)s_sdio_clk_gate.skip_busy_cnt,
                          (unsigned long)(s_sdio_clk_gate.off_cnt ?
                                s_sdio_clk_gate.hist_total_ms /
                                s_sdio_clk_gate.off_cnt : 0U),
                          (unsigned long)s_sdio_clk_gate.hist_min_ms,
                          (unsigned long)s_sdio_clk_gate.hist_max_ms);
                s_sdio_clk_gate.base = 0U;
        }
}

#if CONFIG_SDIO_TC_SEM_WAIT
static int32_t Sdio_Drv_BeginIrqWait(SdioDrvIns *InstancePtr,
                uint16_t NormMask, uint16_t ErrMask)
{
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);
        uint32_t BaseAddress = InstancePtr->Config.BaseAddress;
        uint16_t Reg;

        if ((NormMask == 0U) || (State->ready == 0U) ||
            (State->instance != InstancePtr) ||
            (State->semaphore == NULL) ||
            (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) ||
            (ulPortInterruptNesting != 0UL)) {
                return SDIO_FAILURE;
        }

        taskENTER_CRITICAL();
        (void)xQueueReset(State->semaphore);
        State->norm_sig_en = Sdio_ReadReg16(BaseAddress,
                        SDIO_NORM_INTR_SIG_EN_OFFSET);
        State->err_sig_en = Sdio_ReadReg16(BaseAddress,
                        SDIO_ERR_INTR_SIG_EN_OFFSET);
        State->pending_events = 0U;
        State->norm_mask = NormMask;
        State->err_mask = ErrMask;
        State->active = InstancePtr;

        Reg = Sdio_ReadReg16(BaseAddress, SDIO_NORM_INTR_STS_EN_OFFSET);
        Reg |= NormMask;
        Sdio_WriteReg16(BaseAddress, SDIO_NORM_INTR_STS_EN_OFFSET, Reg);

        Reg = Sdio_ReadReg16(BaseAddress, SDIO_ERR_INTR_STS_EN_OFFSET);
        Reg |= ErrMask;
        Sdio_WriteReg16(BaseAddress, SDIO_ERR_INTR_STS_EN_OFFSET, Reg);

        Reg = State->norm_sig_en | NormMask;
        Sdio_WriteReg16(BaseAddress, SDIO_NORM_INTR_SIG_EN_OFFSET, Reg);

        Reg = State->err_sig_en | ErrMask;
        Sdio_WriteReg16(BaseAddress, SDIO_ERR_INTR_SIG_EN_OFFSET, Reg);
        taskEXIT_CRITICAL();

        return SDIO_SUCCESS;
}

static void Sdio_Drv_EndIrqWait(SdioDrvIns *InstancePtr)
{
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);
        uint32_t BaseAddress = InstancePtr->Config.BaseAddress;
        uint16_t Reg;

        taskENTER_CRITICAL();
        State->active = NULL;

        Reg = Sdio_ReadReg16(BaseAddress, SDIO_NORM_INTR_SIG_EN_OFFSET);
        Reg = (Reg & (uint16_t)~State->norm_mask) |
                (State->norm_sig_en & State->norm_mask);
        Sdio_WriteReg16(BaseAddress, SDIO_NORM_INTR_SIG_EN_OFFSET, Reg);

        Reg = Sdio_ReadReg16(BaseAddress, SDIO_ERR_INTR_SIG_EN_OFFSET);
        Reg = (Reg & (uint16_t)~State->err_mask) |
                (State->err_sig_en & State->err_mask);
        Sdio_WriteReg16(BaseAddress, SDIO_ERR_INTR_SIG_EN_OFFSET, Reg);
        taskEXIT_CRITICAL();
}

static uint16_t Sdio_Drv_GetIrqEvents(SdioDrvIns *InstancePtr)
{
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);
        uint32_t BaseAddress = InstancePtr->Config.BaseAddress;
        uint16_t Events;

        Events = Sdio_ReadReg16(BaseAddress, SDIO_NORM_INTR_STS_OFFSET);
        Events |= State->pending_events;
        Events &= State->norm_mask;

        if (((Events & SDIO_INTR_ERR_MASK) != 0U) &&
            ((Sdio_ReadReg16(BaseAddress, SDIO_ERR_INTR_STS_OFFSET) &
              State->err_mask) == 0U)) {
                Events &= (uint16_t)~SDIO_INTR_ERR_MASK;
        }

        return Events;
}

static uint32_t Sdio_Drv_WaitIrqEvent(SdioDrvIns *InstancePtr,
                uint32_t Timeout, uint32_t *Events)
{
        TickType_t TimeoutTicks;
        uint16_t EventStatus;
        uint32_t Status = SDIO_FAILURE;
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);
#if CONFIG_SDIO_IRQ_WAIT_PRIORITY_BOOST
        /* Keep the highest priority available for system-critical tasks. */
        const UBaseType_t BoostPriority = configMAX_PRIORITIES - 2U;
        TaskStatus_t TaskStatus;
        UBaseType_t BasePriority;
        BaseType_t PriorityBoosted = pdFALSE;
#endif

        if (State->active != InstancePtr) {
                return SDIO_FAILURE;
        }

        TimeoutTicks = pdMS_TO_TICKS((Timeout + 999U) / 1000U);
        if (TimeoutTicks == 0U) {
                TimeoutTicks = 1U;
        }
        *Events = 0U;
        EventStatus = Sdio_Drv_GetIrqEvents(InstancePtr);
        if (EventStatus == 0U) {
#if CONFIG_SDIO_IRQ_WAIT_PRIORITY_BOOST
                /* Do not save a mutex-inherited current priority as the base. */
                vTaskGetInfo(NULL, &TaskStatus, pdFALSE, eInvalid);
                BasePriority = TaskStatus.uxBasePriority;
                if ((TaskStatus.uxCurrentPriority == BasePriority) &&
                    (BasePriority < BoostPriority)) {
                        vTaskPrioritySet(NULL, BoostPriority);
                        PriorityBoosted = pdTRUE;
                }
#endif
                (void)xSemaphoreTake(State->semaphore, TimeoutTicks);
#if CONFIG_SDIO_IRQ_WAIT_PRIORITY_BOOST
                if (PriorityBoosted != pdFALSE) {
                        vTaskPrioritySet(NULL, BasePriority);
                }
#endif
                EventStatus = Sdio_Drv_GetIrqEvents(InstancePtr);
        }

        if (EventStatus != 0U) {
                *Events = EventStatus;
                Status = SDIO_SUCCESS;
        }

        if (Status != SDIO_SUCCESS) {
                *Events = Sdio_Drv_GetIrqEvents(InstancePtr);
#if CONFIG_SDIO_IRQ_WAIT_TRACE
                io_printf("[sdio_irq_wait] timeout wait=0x%04x events=0x%04x pending=0x%04x norm=0x%04x err=0x%04x sig=0x%04x sts_en=0x%04x psr=0x%08lx\n",
                          (unsigned)State->norm_mask, (unsigned)*Events,
                          (unsigned)State->pending_events,
                          (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                                  SDIO_NORM_INTR_STS_OFFSET),
                          (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                                  SDIO_ERR_INTR_STS_OFFSET),
                          (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                                  SDIO_NORM_INTR_SIG_EN_OFFSET),
                          (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                                  SDIO_NORM_INTR_STS_EN_OFFSET),
                          (unsigned long)Sdio_ReadReg(InstancePtr->Config.BaseAddress,
                                  SDIO_PRES_STATE_OFFSET));
#endif
        }

        return Status;
}

static uint32_t Sdio_Drv_WaitTransferDoneEvent(SdioDrvIns *InstancePtr,
                uint32_t Timeout, uint32_t *Events)
{
        const uint16_t NormMask =
                (uint16_t)(SDIO_INTR_TC_MASK | SDIO_INTR_ERR_MASK);
        uint32_t Status;

        if (Sdio_Drv_BeginIrqWait(InstancePtr, NormMask,
                        (uint16_t)SDIO_DATA_ERROR_INTR_MASK) != SDIO_SUCCESS) {
                return Sdio_WaitForEvents(InstancePtr->Config.BaseAddress +
                                SDIO_NORM_INTR_STS_OFFSET,
                                NormMask, NormMask, Timeout, Events);
        }

        Status = Sdio_Drv_WaitIrqEvent(InstancePtr, Timeout, Events);
        Sdio_Drv_EndIrqWait(InstancePtr);
        return Status;
}
#endif

int32_t Sdio_Drv_InitTransferIrqWait(SdioDrvIns *InstancePtr)
{
#if CONFIG_SDIO_TC_SEM_WAIT
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);

        if (State->semaphore == NULL) {
                State->semaphore = xSemaphoreCreateBinary();
                if (State->semaphore == NULL) {
                        return SDIO_FAILURE;
                }
        }

        State->instance = InstancePtr;
        State->active = NULL;
        State->pending_events = 0U;
        State->norm_mask = 0U;
        State->err_mask = 0U;
        State->ready = 1U;
        return SDIO_SUCCESS;
#else
        (void)InstancePtr;
        return SDIO_FAILURE;
#endif
}

void Sdio_Drv_DisableTransferIrqWait(SdioDrvIns *InstancePtr)
{
#if CONFIG_SDIO_TC_SEM_WAIT
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);

        if (State->instance == InstancePtr) {
                taskENTER_CRITICAL();
                State->ready = 0U;
                State->active = NULL;
                taskEXIT_CRITICAL();
        }
#else
        (void)InstancePtr;
#endif
}

void Sdio_Drv_NotifyIrq(SdioDrvIns *InstancePtr, uint16_t Events)
{
#if CONFIG_SDIO_TC_SEM_WAIT
        SdioTransferIrqState *State = Sdio_Drv_IrqStateOf(InstancePtr);
        BaseType_t HigherPriorityTaskWoken = pdFALSE;
        uint16_t ErrMask;
        uint16_t Mask;
        uint16_t Reg;

        if (State->active != InstancePtr) {
                return;
        }

        Mask = State->norm_mask;
        ErrMask = State->err_mask;
        Events &= Mask;
        if (((Events & SDIO_INTR_ERR_MASK) != 0U) &&
            ((Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                             SDIO_ERR_INTR_STS_OFFSET) & ErrMask) == 0U)) {
                Events &= (uint16_t)~SDIO_INTR_ERR_MASK;
        }
        if (Events == 0U) {
                return;
        }

        Reg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                        SDIO_NORM_INTR_SIG_EN_OFFSET);
        Reg &= (uint16_t)~Mask;
        Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
                        SDIO_NORM_INTR_SIG_EN_OFFSET, Reg);

        Reg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
                        SDIO_ERR_INTR_SIG_EN_OFFSET);
        Reg &= (uint16_t)~ErrMask;
        Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
                        SDIO_ERR_INTR_SIG_EN_OFFSET, Reg);

        State->pending_events |= Events;
        (void)xSemaphoreGiveFromISR(State->semaphore,
                        &HigherPriorityTaskWoken);
        portYIELD_FROM_ISR(HigherPriorityTaskWoken);
#else
        (void)InstancePtr;
        (void)Events;
#endif
}


/**************************** Type Definitions *******************************/
#define DIV_ROUND_UP(x,y) \
	(((x) + (y) - 1) / (y))

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/


/*****************************************************************************/
/**
*
* @brief
* Switches the SD card voltage from 3v3 to 1v8
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
******************************************************************************/
int32_t Sdio_Drv_Switch_Voltage(SdioDrvIns *InstancePtr)
{
	int32_t Status = SDIO_SUCCESS;
    // io_printf("Sdio_Drv_Switch_Voltage\n");
	/* Setup the voltage switching sequence */
	Status = Sdio_Drv_SetupVoltageSwitch(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Set the card voltage to 1.8V */
	Status = Sdio_Drv_CardSetVoltage18(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Check if the bus is high */
	Status = Sdio_Drv_CheckBusHigh(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
	}


RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function initiates the transfer to or from SD card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_SetupTransfer(SdioDrvIns *InstancePtr)
{
	uint32_t PresentStateReg;
	int32_t Status;

	if ((InstancePtr->HC_Version != SDIO_HC_SPEC_V3) ||
				((InstancePtr->Host_Caps & SDIO_CAPS_SLOT_TYPE_MASK)
				!= SDIO_CAPS_EMB_SLOT)) {
		if(InstancePtr->Config.CardDetect != 0U) {
			/* Check status to ensure card is initialized */
			PresentStateReg = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
					SDIO_PRES_STATE_OFFSET);
			if ((PresentStateReg & SDIO_PSR_CARD_INSRT_MASK) == 0x0U) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
		}
	}

	/* Set block size to 512 if not already set */
	if(Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			SDIO_BLK_SIZE_OFFSET) != SDIO_BLK_SIZE_512_MASK ) {
		Status = Sd_Dev_SetBlkSize(InstancePtr,
			SDIO_BLK_SIZE_512_MASK);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;

}

/*****************************************************************************/
/**
* @brief
* This function resets the SD card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Value is the type of reset
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_Reset(SdioDrvIns *InstancePtr, uint8_t Value)
{
	int32_t Status;

	/* "Software reset for all" is initiated */
	Sdio_WriteReg8(InstancePtr->Config.BaseAddress, SDIO_SW_RST_OFFSET,
			Value);

	Status = Sdio_Drv_CheckResetDone(InstancePtr, Value);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	sdio_Sleep(4000U);

	RETURN_PATH:
		return Status;
}

/*****************************************************************************/
/**
* @brief
* This function sets bit to start execution of tuning.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_SetExecTuning(SdioDrvIns *InstancePtr)
{
    uint16_t uhs_mode=0;
    uint16_t CtrlReg;
    // io_printf("Sdio_Drv_SetExecTuning\n");
    CtrlReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET);
    CtrlReg |= SDIO_HC2_EXEC_TNG_MASK;
    uhs_mode=CtrlReg &SDIO_HC2_UHS_MODE_MASK;
    if(2==uhs_mode)
    {
        CtrlReg |= SDIO_HC2_DRV_STR_C_MASK;
    }
    else if(3==uhs_mode)
    {
        CtrlReg |= SDIO_HC2_DRV_STR_D_MASK;
    }
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET, CtrlReg);
}

/*****************************************************************************/
/**
* @brief
* This function does SD mode initialization.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if initialization is successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_SdModeInit(SdioDrvIns *InstancePtr)
{
	int32_t Status;
#ifdef __ICCARM__
#pragma data_alignment = 32
	static uint8_t SCR[64] = { 0U };
	static uint8_t ReadBuff[64] = { 0U };
#else
	static uint8_t SCR[64] __attribute__ ((aligned(32))) = { 0U };
	static uint8_t ReadBuff[64] __attribute__ ((aligned(32))) = { 0U };
#endif

	Status = Sd_Dev_Get_BusWidth(InstancePtr, SCR);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((SCR[1] & WIDTH_4_BIT_SUPPORT) != 0U) {
		InstancePtr->BusWidth = SDIO_4_BIT_WIDTH;
		Status = Sd_Dev_Change_BusWidth(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

#if SD_HS_MODE_ENABLE
	// if((PLAT_getChipVersion()==0)||(PLAT_getChipVersion()==1)) //@tingting_0903 temp
	{
		/* Get speed supported by device */
		Status = Sd_Dev_Get_BusSpeed(InstancePtr, ReadBuff);
		if (Status != SDIO_SUCCESS) {
			goto RETURN_PATH;
		}


		if (InstancePtr->Switch1v8 != 0U) {

			/* Identify the UHS mode supported by card */
			Sdio_Drv_Identify_UhsMode(InstancePtr, ReadBuff);

			Status = Sd_Dev_Change_BusSpeed(InstancePtr);
			if (Status != SDIO_SUCCESS) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
			io_printf("[sd] UHS mode=%u bus=%luHz width=%u signal=%umV\r\n",
				  (unsigned)InstancePtr->Mode,
				  (unsigned long)InstancePtr->BusSpeed,
				  (unsigned)InstancePtr->BusWidth,
				  InstancePtr->Switch1v8 ? 1800U : 3300U);
		} else {
			/*
			* card supports CMD6 when SD_SPEC field in SCR register
			* indicates that the Physical Layer Specification Version
			* is 1.10 or later. So for SD v1.0 cmd6 is not supported.
			*/
			if (SCR[0] != 0U) {
				/* Check for high speed support */
				if (((ReadBuff[13] & HIGH_SPEED_SUPPORT) != 0U) &&
						(InstancePtr->BusWidth >= SDIO_4_BIT_WIDTH)) {
					InstancePtr->Mode = SDIO_HIGH_SPEED_MODE;
					if (InstancePtr->Config.OTapDly_SDR_Clk50 &&
						InstancePtr->Config.ITapDly_SDR_Clk50) {
						InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk50;
						InstancePtr->ITapDelay = InstancePtr->Config.ITapDly_SDR_Clk50;
						if ((InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) &&
							(InstancePtr->ITapDelay == SD_ITAPDLYSEL_HSD)) {
							InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_HSD;
						}
					} else if (InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) {
						InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_HSD;
						InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_HSD;
					} else {
						InstancePtr->ITapDelay = SD_ITAPDLYSEL_HSD;
						InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_HSD;
					}

					Status = Sd_Dev_Change_BusSpeed(InstancePtr);
					if (Status != SDIO_SUCCESS) {
						Status = SDIO_FAILURE;
						goto RETURN_PATH;
					}
				}
			}
		}
	}
#endif

	Status = Sd_Dev_SetBlkSize(InstancePtr, SDIO_BLK_SIZE_512_MASK);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function does MMC mode initialization.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if initialization is successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_MmcModeInit(SdioDrvIns *InstancePtr)
{
	int32_t Status;
#ifdef __ICCARM__
#pragma data_alignment = 32
	static uint8_t ExtCsd[512];
#else
	static uint8_t ExtCsd[512] __attribute__ ((aligned(32)));
#endif
    io_printf("Sdio_Drv_MmcModeInit\n");
	InstancePtr->BusWidth = SDIO_4_BIT_WIDTH;
	Status = Sd_Dev_Change_BusWidth(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sd_Dev_Get_Mmc_ExtCsd(InstancePtr, ExtCsd);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    io_printf("Sdio_Drv_MmcModeInit,CSD_DEVICE_TYPE_BYTE:%d,BusWidth:%d\n",ExtCsd[EXT_CSD_DEVICE_TYPE_BYTE],InstancePtr->BusWidth);
	InstancePtr->SectorCount = ((uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE4]) << 24;
	InstancePtr->SectorCount |= (uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE3] << 16;
	InstancePtr->SectorCount |= (uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE2] << 8;
	InstancePtr->SectorCount |= (uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE1];

	if (((ExtCsd[EXT_CSD_DEVICE_TYPE_BYTE] &
			EXT_CSD_DEVICE_TYPE_HIGH_SPEED) != 0U) &&
			(InstancePtr->BusWidth >= SDIO_4_BIT_WIDTH)) {
		InstancePtr->Mode = SDIO_HIGH_SPEED_MODE;
		Status = Sd_Dev_Change_BusSpeed(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		Status = Sd_Dev_Get_Mmc_ExtCsd(InstancePtr, ExtCsd);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		if (ExtCsd[EXT_CSD_HS_TIMING_BYTE] != EXT_CSD_HS_TIMING_HIGH) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function does eMMC mode initialization.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if initialization is successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_EmmcModeInit(SdioDrvIns *InstancePtr)
{
	int32_t Status;

#ifdef __ICCARM__
#pragma data_alignment = 32
	static uint8_t ExtCsd[512];
#else
	static uint8_t ExtCsd[512] __attribute__ ((aligned(32)));
#endif

	if ((InstancePtr->HC_Version == SDIO_HC_SPEC_V3) &&
			(InstancePtr->Config.BusWidth == SDIO_WIDTH_8)) {
		/* in case of eMMC data width 8-bit */
		InstancePtr->BusWidth = SDIO_8_BIT_WIDTH;
	} else if (InstancePtr->Config.BusWidth == SDIO_WIDTH_4) {
		/* in case of eMMC data width 4-bit */
		InstancePtr->BusWidth = SDIO_4_BIT_WIDTH;
	} else {
		/* in case of eMMC data width 1-bit */
		InstancePtr->BusWidth = SDIO_1_BIT_WIDTH;
	}

	Status = Sd_Dev_Change_BusWidth(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Get Extended CSD */
	Status = Sd_Dev_Get_Mmc_ExtCsd(InstancePtr, ExtCsd);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	InstancePtr->SectorCount = ((uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE4]) << 24;
	InstancePtr->SectorCount |= (uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE3] << 16;
	InstancePtr->SectorCount |= (uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE2] << 8;
	InstancePtr->SectorCount |= (uint32_t)ExtCsd[EXT_CSD_SEC_COUNT_BYTE1];
    
	Sdio_Drv_IdentifyEmmcMode(InstancePtr, ExtCsd);
    io_printf("Sdio_Drv_EmmcModeInit,CSD_DEVICE_TYPE_BYTE:%d,BusWidth:%d,Mode;%d\n",ExtCsd[EXT_CSD_DEVICE_TYPE_BYTE],InstancePtr->BusWidth,InstancePtr->Mode);
	if (InstancePtr->Mode != SDIO_DEFAULT_SPEED_MODE) {
		Status = Sd_Dev_Change_BusSpeed(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		Status = Sdio_Drv_CheckEmmcTiming(InstancePtr, ExtCsd);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		if (InstancePtr->Mode == SDIO_DDR52_MODE) {
			Status = Sd_Dev_Change_BusWidth(InstancePtr);
			if (Status != SDIO_SUCCESS) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
		}
	}

	/* Enable Rst_n_Fun bit if it is disabled */
	if(ExtCsd[EXT_CSD_RST_N_FUN_BYTE] == EXT_CSD_RST_N_FUN_TEMP_DIS) {
		Status = Sd_Dev_Set_Mmc_ExtCsd(InstancePtr, SDIO_MMC_RST_FUN_EN_ARG);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function disables the bus power.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_DisableBusPower(SdioDrvIns *InstancePtr)
{
	/* Disable SD bus power and issue eMMC HW reset */
	if (InstancePtr->HC_Version == SDIO_HC_SPEC_V3) {
		Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
				SDIO_POWER_CTRL_OFFSET, SDIO_PC_EMMC_HW_RST_MASK);
	} else {
		Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
				SDIO_POWER_CTRL_OFFSET, 0x0);
	}

	/* 1ms delay to poweroff card */
	(void)sdio_Sleep(1000U);
}

/*****************************************************************************/
/**
* @brief
* This function enables the bus power.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_EnableBusPower(SdioDrvIns *InstancePtr)
{
	/* Select voltage and enable bus power. */
	if (InstancePtr->HC_Version == SDIO_HC_SPEC_V3) {
		Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
				SDIO_POWER_CTRL_OFFSET,
				(SDIO_PC_BUS_VSEL_3V3_MASK | SDIO_PC_BUS_PWR_MASK) &
				~SDIO_PC_EMMC_HW_RST_MASK);
	} else {
		Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
				SDIO_POWER_CTRL_OFFSET,
				SDIO_PC_BUS_VSEL_3V3_MASK | SDIO_PC_BUS_PWR_MASK);
	}

	/* 0.2ms Delay after bus power on*/
	sdio_Sleep(200);
}

/*****************************************************************************/
/**
* @brief
* This function enumerates the SD card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_SdCardEnum(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	/* Check if the card is present */
    // io_printf("Sdio_Drv_SdCardEnum  start\n");
	Status = Sdio_Drv_CheckCardDetect(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sdio_Drv_CheckCardDetect  done\n");

	/* Reset the SD card */
	Status = Sdio_Drv_CardReset(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sdio_Drv_CardReset  done\n");

	/* Get the card interface condition */
	Status = Sdio_Drv_CardIfCond(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sdio_Drv_CardIfCond  done\n");

	/* Get the card operating condition */
	Status = Sdio_Drv_CardOpCond(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sdio_Drv_CardOpCond done\n");

	/* Get the card ID */
	Status = Sdio_Drv_GetCardId(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sdio_Drv_GetCardIddone\n");

	/* Get the CSD register */
	Status = Sdio_Drv_GetCsd(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sdio_Drv_GetCsd\n");

	/* Change clock to default clock 25MHz */
	/*
	 * SD default speed mode timing should be closed at 19 MHz.
	 * The reason for this is SD requires a voltage level shifter.
	 * This limitation applies to ZynqMPSoC.
	 */
 
	if (InstancePtr->HC_Version == SDIO_HC_SPEC_V3) {
		InstancePtr->BusSpeed = SD_CLK_19_MHZ;
	} else {

		InstancePtr->BusSpeed = SD_CLK_25_MHZ; //25M for normal mode
		//InstancePtr->BusSpeed = SD_CLK_20_MHZ; //20M for clock check, case will fail

	}
	Status = Sd_Dev_Change_ClkFreq(InstancePtr, InstancePtr->BusSpeed);
    // io_printf("SD_Change_ClkFreq to %d\n", InstancePtr->BusSpeed );
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Select the card to transition to transfer state */
	Status = Sd_Dev_Select_Card(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("Sd_Dev_Select_Card success\n");

	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;
}

/*****************************************************************************/
/**
* @brief
* This function enumerates the MMC card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_MmcCardEnum(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	/* Check if the card is preset */
	Status = Sdio_Drv_CheckCardDetect(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Reset the card */
	Status = Sdio_Drv_CardReset(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Get the card operating condition */
	Status = Sdio_Drv_CardOpCond(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Get the card ID */
	Status = Sdio_Drv_GetCardId(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Get the CSD register */
	Status = Sdio_Drv_GetCsd(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Change clock to default clock 26MHz */
	InstancePtr->BusSpeed = SD_CLK_26_MHZ;
	Status = Sd_Dev_Change_ClkFreq(InstancePtr, InstancePtr->BusSpeed);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Send select card command to transition to transfer state */
	Status = Sd_Dev_Select_Card(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function performs SD tuning.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_Execute_Tuning(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t tmpReg32;
	uint32_t at_start_r_value;
#if 0
	/* Issue DLL Reset to load new SDHC tuned tap values */
	Status = Sdio_Drv_DllReset(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
#endif
    io_printf("Sdio_Drv_Execute_Tuning\n");

	tmpReg32 =Sdio_ReadReg(InstancePtr->Config.BaseAddress,0);

    
    InstancePtr->current_ph_code=0;
    InstancePtr->max_ph_code=0;
#if SD_SW_TUNING_ENABLE
	/* Perform the soft tuning */
    InstancePtr->current_ph_code=0;
	Status = Sdio_Drv_SoftTuning(InstancePtr);

	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

#else 
	/* Perform the auto tuning */
	Status = Sdio_Drv_AutoTuning(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

#if 0	
    at_start_r_value=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
    at_start_r_value=(at_start_r_value & (~(uint32_t)0xff))+0x6e; 
    io_printf("Sdio_Drv_Execute_Tuning at_start_r_value1=0x%x\n",at_start_r_value);
    
    Sdio_WriteReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET, at_start_r_value);

    at_start_r_value=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
    io_printf("Sdio_Drv_Execute_Tuning at_start_r_value2=0x%x\n",at_start_r_value);
#endif
#endif
	
#if 0
	/* Issue DLL Reset to load new SDHC tuned tap values */
	Status = Sdio_Drv_DllReset(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
#endif


	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;

}

/*****************************************************************************/
/**
* @brief
* This function is used to enable the clock.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	ClockReg is the clock value to be set.
*
* @return
* 		- SDIO_SUCCESS if success
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_EnableClock(SdioDrvIns *InstancePtr, uint16_t ClockReg)
{
	uint32_t Timeout = 150000U;
	int32_t Status;
	uint16_t ClkReg = ClockReg;
    uint16_t tmpReg = 0;
	tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress ,SDIO_CLK_CTRL_OFFSET) ;
    //io_printf("--Clock reg1=0x%x\n", ClockReg);


	ClkReg |= (uint16_t)SDIO_CC_INT_CLK_EN_MASK;
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET, ClkReg);

	/* Wait for 150ms for internal clock to stabilize */
	Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_CLK_CTRL_OFFSET,
			SDIO_CC_INT_CLK_STABLE_MASK, SDIO_CC_INT_CLK_STABLE_MASK, Timeout);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	/* Enable SD clock */
	ClkReg |= SDIO_CC_SD_CLK_EN_MASK;
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET, ClkReg);
	//io_printf("--Clock reg2=0x%x\n", ClkReg);

	tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress ,SDIO_CLK_CTRL_OFFSET) ;		
    //io_printf("--Clock reg3=0x%x\n", tmpReg);
	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to calculate the bus speed.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Arg is the argument to be sent along with the command.
* 		This could be address or any other information
*
* @return
* 		- SDIO_SUCCESS if success
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_CalcBusSpeed(SdioDrvIns *InstancePtr, uint32_t *Arg)
{
	int32_t Status = SDIO_SUCCESS;

	if (InstancePtr->CardType == SDIO_CARD_SD) {
		switch (InstancePtr->Mode) {
		case SDIO_UHS_SPEED_MODE_SDR12:
			*Arg = SDIO_SWITCH_CMD_SDR12_SET|SD_SET_COMMAND_DEFAULT|SD_DRIVER_TYPE_B|SD_SET_CURRENT_LIMIT_200;
			InstancePtr->BusSpeed = SDIO_SD_SDR12_MAX_CLK;
			break;
		case SDIO_UHS_SPEED_MODE_SDR25:
			*Arg = SDIO_SWITCH_CMD_SDR25_SET|SD_SET_COMMAND_DEFAULT|SD_DRIVER_TYPE_B|SD_SET_CURRENT_LIMIT_200;
			InstancePtr->BusSpeed = SDIO_SD_SDR25_MAX_CLK;
			break;
		case SDIO_UHS_SPEED_MODE_SDR50:
			*Arg = SDIO_SWITCH_CMD_SDR50_SET|SD_SET_COMMAND_RESERVED|SD_DRIVER_TYPE_C|SD_SET_CURRENT_LIMIT_600;
			InstancePtr->BusSpeed = SDIO_SD_SDR50_MAX_CLK;
			break;
		case SDIO_UHS_SPEED_MODE_SDR104:
			*Arg = SDIO_SWITCH_CMD_SDR104_SET|SD_SET_COMMAND_OPT|SD_DRIVER_TYPE_D|SD_SET_CURRENT_LIMIT_800;
			InstancePtr->BusSpeed = SDIO_SD_SDR104_MAX_CLK;
			break;
		case SDIO_UHS_SPEED_MODE_DDR50:
			*Arg = SDIO_SWITCH_CMD_DDR50_SET;
			InstancePtr->BusSpeed = SDIO_SD_DDR50_MAX_CLK;
			break;
		case SDIO_HIGH_SPEED_MODE:
			*Arg = SDIO_SWITCH_CMD_HS_SET;
			InstancePtr->BusSpeed = SDIO_CLK_50_MHZ;
			break;
		default:
			Status = SDIO_FAILURE;
			break;
		}
	} else {
		switch (InstancePtr->Mode) {
		case SDIO_HS200_MODE:
			*Arg = SDIO_MMC_HS200_ARG;
			InstancePtr->BusSpeed = SDIO_MMC_HS200_MAX_CLK;
			break;
		case SDIO_DDR52_MODE:
			*Arg = SDIO_MMC_HIGH_SPEED_ARG;
			InstancePtr->BusSpeed = SDIO_MMC_DDR_MAX_CLK;
			break;
		case SDIO_HIGH_SPEED_MODE:
			*Arg = SDIO_MMC_HIGH_SPEED_ARG;
			InstancePtr->BusSpeed = SDIO_MMC_HSD_MAX_CLK;
			break;
		default:
			Status = SDIO_FAILURE;
			break;
		}
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to do the DMA transfer to or from SD card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	BlkCnt - Block count passed by the user.
* @param	BlkSize - Block size passed by the user.
* @param	Buff - Pointer to the data buffer for a DMA transfer.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 			is in progress or command or data inhibit is set
*
******************************************************************************/
void Sdio_Drv_SetupReadDma(SdioDrvIns *InstancePtr, uint16_t BlkCnt, uint16_t BlkSize, uint8_t *Buff)
{
	BlkSize &= SDIO_BLK_SIZE_MASK;

	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_BLK_SIZE_OFFSET, BlkSize);

	if (InstancePtr->Dma64BitAddr >= ADDRESS_BEYOND_32BIT) {
		Sdio_Drv_SetupADMA2DescTbl64Bit(InstancePtr, BlkCnt);
	} else {
		Sdio_Drv_SetupADMA2DescTbl(InstancePtr, BlkCnt, Buff);
		if (InstancePtr->Config.IsCacheCoherent == 0U) {
			bsp_dcache_invalidate_range((uintptr_t)Buff,
				(size_t)((intptr_t)BlkCnt * (intptr_t)BlkSize));
		}
	}

	if (BlkCnt == 1U) {
		InstancePtr->TransferMode = SDIO_TM_BLK_CNT_EN_MASK |
			SDIO_TM_DAT_DIR_SEL_MASK | SDIO_TM_DMA_EN_MASK;
	} else {
		// Sdio do NOT set SDIO_TM_AUTO_CMD12_EN_MASK
		if (InstancePtr->CardType == SDIO_CARD_SDIO) {
			InstancePtr->TransferMode =
				SDIO_TM_BLK_CNT_EN_MASK | SDIO_TM_DAT_DIR_SEL_MASK |
				SDIO_TM_DMA_EN_MASK | SDIO_TM_MUL_SIN_BLK_SEL_MASK;
		} else {
			InstancePtr->TransferMode = SDIO_TM_AUTO_CMD12_EN_MASK |
				SDIO_TM_BLK_CNT_EN_MASK | SDIO_TM_DAT_DIR_SEL_MASK |
				SDIO_TM_DMA_EN_MASK | SDIO_TM_MUL_SIN_BLK_SEL_MASK;
		}
	}
}

/*****************************************************************************/
/**
* @brief
* This function is used to do the DMA transfer to or from SD card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	BlkCnt - Block count passed by the user.
* @param	BlkSize - Block size passed by the user.
* @param	Buff - Pointer to the data buffer for a DMA transfer.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 			is in progress or command or data inhibit is set
*
******************************************************************************/
void Sdio_Drv_SetupWriteDma(SdioDrvIns *InstancePtr, uint16_t BlkCnt, uint16_t BlkSize, const uint8_t *Buff)
{
	BlkSize &= SDIO_BLK_SIZE_MASK;

	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_BLK_SIZE_OFFSET, BlkSize);

	if (InstancePtr->Dma64BitAddr >= ADDRESS_BEYOND_32BIT) {
		Sdio_Drv_SetupADMA2DescTbl64Bit(InstancePtr, BlkCnt);
	} else {
		Sdio_Drv_SetupADMA2DescTbl(InstancePtr, BlkCnt, Buff);
		if (InstancePtr->Config.IsCacheCoherent == 0U) {
			uint32_t bytes = (uint32_t)BlkCnt * BlkSize;
			if (!uni_netbuf_dma_clean_range(Buff, bytes))
				bsp_dcache_clean_range((uintptr_t)Buff, bytes);
		}
	}

	if (BlkCnt == 1U) {
		InstancePtr->TransferMode = SDIO_TM_BLK_CNT_EN_MASK |
			SDIO_TM_DMA_EN_MASK;
	} else {
		// Sdio do NOT set SDIO_TM_AUTO_CMD12_EN_MASK
		if (InstancePtr->CardType == SDIO_CARD_SDIO) {
			InstancePtr->TransferMode =
				SDIO_TM_BLK_CNT_EN_MASK |
				SDIO_TM_MUL_SIN_BLK_SEL_MASK | SDIO_TM_DMA_EN_MASK;
		} else {
			InstancePtr->TransferMode =  SDIO_TM_AUTO_CMD12_EN_MASK |
				SDIO_TM_BLK_CNT_EN_MASK |
				SDIO_TM_MUL_SIN_BLK_SEL_MASK | SDIO_TM_DMA_EN_MASK;
		}
	}
}

/*****************************************************************************/
/**
*
* @brief
* API to setup ADMA2 descriptor table for 32-bit DMA
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	BlkCnt - block count.
* @param	Buff pointer to data buffer.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_Setup32ADMA2DescTbl(SdioDrvIns *InstancePtr, uint32_t BlkCnt, const uint8_t *Buff)
{
	uint32_t TotalDescLines;
	uint32_t DescNum;
	uint32_t BlkSize;

	/* Setup ADMA2 - Write descriptor table and point ADMA SAR to it */
	BlkSize = (uint32_t)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
					SDIO_BLK_SIZE_OFFSET) &
					SDIO_BLK_SIZE_MASK;

	if((BlkCnt*BlkSize) < SDIO_DESC_MAX_LENGTH) {
		TotalDescLines = 1U;
	} else {
		TotalDescLines = ((BlkCnt*BlkSize) / SDIO_DESC_MAX_LENGTH);
		if (((BlkCnt * BlkSize) % SDIO_DESC_MAX_LENGTH) != 0U) {
			TotalDescLines += 1U;
		}
	}

	for (DescNum = 0U; DescNum < (TotalDescLines - 1U); DescNum++) {
		InstancePtr->Adma2_DescrTbl32[DescNum].Address =
				(uint32_t)((uintptr_t)Buff + ((uintptr_t)DescNum*SDIO_DESC_MAX_LENGTH));
		InstancePtr->Adma2_DescrTbl32[DescNum].Attribute =
				SDIO_DESC_TRAN | SDIO_DESC_VALID;
		InstancePtr->Adma2_DescrTbl32[DescNum].Length = 0U;
	}

	InstancePtr->Adma2_DescrTbl32[TotalDescLines - 1U].Address =
			(uint32_t)((uintptr_t)Buff + ((uintptr_t)DescNum*SDIO_DESC_MAX_LENGTH));

	InstancePtr->Adma2_DescrTbl32[TotalDescLines - 1U].Attribute =
			SDIO_DESC_TRAN | SDIO_DESC_END | SDIO_DESC_VALID;

	InstancePtr->Adma2_DescrTbl32[TotalDescLines - 1U].Length =
			(uint16_t)((BlkCnt*BlkSize) - (uint32_t)(DescNum*SDIO_DESC_MAX_LENGTH));

	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_OFFSET,
			(uint32_t)((uintptr_t)&(InstancePtr->Adma2_DescrTbl32[0]) & ~(uint32_t)0x0U));

}

/*****************************************************************************/
/**
*
* @brief
* API to setup ADMA2 descriptor table for 64-bit DMA
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	BlkCnt - block count.
* @param	Buff pointer to data buffer.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_Setup64ADMA2DescTbl(SdioDrvIns *InstancePtr, uint32_t BlkCnt, const uint8_t *Buff)
{
	uint32_t TotalDescLines;
	uint32_t DescNum;
	uint32_t BlkSize;

	/* Setup ADMA2 - Write descriptor table and point ADMA SAR to it */
	BlkSize = (uint32_t)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
					SDIO_BLK_SIZE_OFFSET) &
					SDIO_BLK_SIZE_MASK;

	if((BlkCnt*BlkSize) < SDIO_DESC_MAX_LENGTH) {
		TotalDescLines = 1U;
	} else {
		TotalDescLines = ((BlkCnt*BlkSize) / SDIO_DESC_MAX_LENGTH);
		if (((BlkCnt * BlkSize) % SDIO_DESC_MAX_LENGTH) != 0U) {
			TotalDescLines += 1U;
		}
	}

	/* T4 reserves 1536 B per controller for ADMA2-32. Never let a
	 * legacy 64-bit request write past that same physical slot. */
	if (TotalDescLines > U560_SDIO_ADMA2_DESC_SLOT_SIZE /
	                     sizeof(Sdio_Drv_Adma2Descriptor64)) {
		io_printf("SDIO ADMA64 table exceeds TOPRAM slot\n");
		configASSERT(0);
		return;
	}

	for (DescNum = 0U; DescNum < (TotalDescLines - 1U); DescNum++) {
		InstancePtr->Adma2_DescrTbl64[DescNum].Address =
				((uintptr_t)Buff + ((uintptr_t)DescNum*SDIO_DESC_MAX_LENGTH));
		InstancePtr->Adma2_DescrTbl64[DescNum].Attribute =
				SDIO_DESC_TRAN | SDIO_DESC_VALID;
		InstancePtr->Adma2_DescrTbl64[DescNum].Length = 0U;
	}

	InstancePtr->Adma2_DescrTbl64[TotalDescLines - 1U].Address =
			(uint64_t)((uintptr_t)Buff + ((uintptr_t)DescNum*SDIO_DESC_MAX_LENGTH));

	InstancePtr->Adma2_DescrTbl64[TotalDescLines - 1U].Attribute =
			SDIO_DESC_TRAN | SDIO_DESC_END | SDIO_DESC_VALID;

	InstancePtr->Adma2_DescrTbl64[TotalDescLines - 1U].Length =
			(uint16_t)((BlkCnt*BlkSize) - (uint32_t)(DescNum*SDIO_DESC_MAX_LENGTH));

	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_OFFSET,
			(uint32_t)((uintptr_t)&(InstancePtr->Adma2_DescrTbl64[0]) & ~(uint32_t)0x0U));

}

/*****************************************************************************/
/**
* @brief
* This function is used calculate the clock divisor value.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	SelFreq is the selected frequency
*
* @return	Clock divisor value
*
******************************************************************************/
uint32_t Sdio_Drv_CalcClock(SdioDrvIns *InstancePtr, uint32_t SelFreq)
{
	uint16_t ClockVal = 0U;
	uint16_t DivCnt;
	uint16_t Divisor = 0U;

	if (InstancePtr->HC_Version == SDIO_HC_SPEC_V3) {
		/* Calculate divisor */
		if (InstancePtr->Config.InputClockHz <= SelFreq) {
			Divisor = 0U;
		} else {
			for (DivCnt = 2U; DivCnt <= SDIO_CC_EXT_MAX_DIV_CNT; DivCnt += 2U) {
				if (((InstancePtr->Config.InputClockHz) / DivCnt) <= SelFreq) {
					Divisor = DivCnt >> 1;
					break;
				}
			}
		}
	} else {
		/* Calculate divisor */
		if (InstancePtr->HC_Version == SDIO_HC_SPEC_V6) {
			Divisor = DIV_ROUND_UP(InstancePtr->Config.InputClockHz, SelFreq);
			if ( Divisor >= 1)
				Divisor--;
		} else {
			for (DivCnt = 0x1U; DivCnt <= SDIO_CC_MAX_DIV_CNT; DivCnt <<= 1U) {
				if (((InstancePtr->Config.InputClockHz) / DivCnt) <= SelFreq) {
					Divisor = DivCnt / 2U;
					break;
				}
			}
		}
	}


	ClockVal |= (Divisor & SDIO_CC_SDCLK_FREQ_SEL_MASK) << SDIO_CC_DIV_SHIFT;
#if (CONFIG_CPTOP_VERSION==0x2)
    uint8_t  upper_sel = 0;
    // 1. 根据传入的基准时钟频率，确定 UPPER_FREQ_SEL 的值
    switch (InstancePtr->Config.InputClockHz) {
        case SD_CLK_20_MHZ:
            upper_sel = 0;
            break;
        case SD_CLK_26_MHZ:
            upper_sel = 1;
            break;
        case SD_CLK_200_MHZ:
            upper_sel = 2;
            break;
        case SD_CLK_600_MHZ:
            upper_sel = 3;
            break;
        default:

 		    break;
    }

	ClockVal |= (upper_sel & SDIO_CC_SDCLK_FREQ_SEL_EXT_MASK) << SDIO_CC_EXT_DIV_SHIFT;
	ClockVal |= ((Divisor >> 8U) & SDIO_CC_SDCLK_FREQ_SEL_EXT_MASK) << SDIO_CC_EXT_DIV_SHIFT;		

#endif

	return ClockVal;
}

/*****************************************************************************/
/**
*
* @brief
* API to Set or Reset the DLL
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	EnRst is a flag indicating whether to Assert or De-assert Reset.
*
* @return	None
*
* @note		This API is specific to ZynqMP platform.
*
******************************************************************************/
void Sdio_Drv_DllRstCtrl(SdioDrvIns *InstancePtr, uint8_t EnRst)
{
#ifndef versal
	uint32_t BaseAddress;
	uint32_t DllCtrl;

	BaseAddress = InstancePtr->Config.BaseAddress;
	if (BaseAddress == U560_SDIO_0_BASEADDR) {
		DllCtrl = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_DLL_CTRL);
		if (EnRst == 1U) {
			DllCtrl |= SD0_DLL_RST;
		} else {
			DllCtrl &= ~SD0_DLL_RST;
		}
		Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_DLL_CTRL, DllCtrl);
	} else {
		DllCtrl = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_DLL_CTRL);
		if (EnRst == 1U) {
			DllCtrl |= SD1_DLL_RST;
		} else {
			DllCtrl &= ~SD1_DLL_RST;
		}
		Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_DLL_CTRL, DllCtrl);

	}
#else
	(void)InstancePtr;
	(void)EnRst;
#endif
}

/*****************************************************************************/
/**
*
* @brief
* Function to configure the Tap Delays.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_ConfigTapDelay(SdioDrvIns *InstancePtr)
{
	uint32_t BaseAddress;
	uint32_t TapDelay;
	uint32_t ITapDelay;
	uint32_t OTapDelay;

	BaseAddress = InstancePtr->Config.BaseAddress;
	TapDelay = 0U;
	ITapDelay = InstancePtr->ITapDelay;
	OTapDelay = InstancePtr->OTapDelay;

	if (BaseAddress == U560_SDIO_0_BASEADDR) {
		if (ITapDelay != 0U) {
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY);
			TapDelay |= SD0_ITAPCHGWIN;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
			/* Program the ITAPDLY */
			TapDelay |= SD0_ITAPDLYENA;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
			TapDelay &= ~SD0_ITAPDLY_SEL_MASK;
			TapDelay |= ITapDelay;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
			TapDelay &= ~SD0_ITAPCHGWIN;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
		} else {
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY);
			TapDelay &= ~((uint32_t)SD0_ITAPDLY_SEL_MASK | (uint32_t)SD0_ITAPCHGWIN | (uint32_t)SD0_ITAPDLYENA);
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
		}
		if (OTapDelay != 0U) {
			/* Program the OTAPDLY */
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY);
			TapDelay &= ~SD0_OTAPDLY_SEL_MASK;
			TapDelay |= OTapDelay;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY, TapDelay);
		} else {
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY);
			TapDelay &= ~SD0_OTAPDLY_SEL_MASK;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY, TapDelay);
		}
	} else {
		ITapDelay = ITapDelay << 16U;
		OTapDelay = OTapDelay << 16U;
		if (ITapDelay != 0U) {
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY);
			TapDelay |= SD1_ITAPCHGWIN;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
			/* Program the ITAPDLY */
			TapDelay |= SD1_ITAPDLYENA;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
			TapDelay &= ~SD1_ITAPDLY_SEL_MASK;
			TapDelay |= ITapDelay;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
			TapDelay &= ~SD1_ITAPCHGWIN;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
		} else {
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY);
			TapDelay &= ~(uint32_t)(SD1_ITAPDLY_SEL_MASK | SD1_ITAPCHGWIN | SD1_ITAPDLYENA);
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_ITAPDLY, TapDelay);
		}
		if (OTapDelay != 0U) {
			/* Program the OTAPDLY */
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY);
			TapDelay &= ~SD1_OTAPDLY_SEL_MASK;
			TapDelay |= OTapDelay;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY, TapDelay);
		} else {
			TapDelay = Sdio_ReadReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY);
			TapDelay &= ~SD1_OTAPDLY_SEL_MASK;
			Sdio_WriteReg(InstancePtr->SlcrBaseAddr, SD_OTAPDLY, TapDelay);
		}

	}
}

/*****************************************************************************/
/**
* @brief
* This function is used to set voltage to 1.8V.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_SetVoltage18(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint16_t CtrlReg;
	uint8_t PowerReg;

	(void)sdio_Sleep(2000U);

	/* SDIO0 is fixed 1.8V, no rail action needed */

	/* Enable 1.8V signaling in SDHCI controller */
	CtrlReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			SDIO_HOST_CTRL2_OFFSET);
	CtrlReg |= SDIO_HC2_1V8_EN_MASK;
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET,
			CtrlReg);

	(void)sdio_Sleep(5000U);

	Status = Sdio_Drv_CheckVoltage18(InstancePtr);
	if (Status != SDIO_SUCCESS)
		Status = SDIO_FAILURE;

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used configure the Power Level.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_ConfigPower(SdioDrvIns *InstancePtr)
{
	uint8_t PowerLevel;

	if ((InstancePtr->Host_Caps & SDIO_CAP_VOLT_3V3_MASK) != 0U) {
		PowerLevel = SDIO_PC_BUS_VSEL_3V3_MASK;
	} else if ((InstancePtr->Host_Caps & SDIO_CAP_VOLT_3V0_MASK) != 0U) {
		PowerLevel = SDIO_PC_BUS_VSEL_3V0_MASK;
	} else if ((InstancePtr->Host_Caps & SDIO_CAP_VOLT_1V8_MASK) != 0U) {
		PowerLevel = SDIO_PC_BUS_VSEL_1V8_MASK;
	} else {
		PowerLevel = 0U;
	}

	/* Select voltage based on capability and enable bus power. */
	Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
			SDIO_POWER_CTRL_OFFSET,
			PowerLevel | SDIO_PC_BUS_PWR_MASK);
}

/*****************************************************************************/
/**
* @brief
* This function is used configure the DMA.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_ConfigDma(SdioDrvIns *InstancePtr)
{
	/* Force ADMA2 32-bit mode. */
	Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
			SDIO_HOST_CTRL1_OFFSET,
			SDIO_HC_DMA_ADMA2_32_MASK);
}

/*****************************************************************************/
/**
* @brief
* This function is used configure the Interrupts.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_ConfigInterrupt(SdioDrvIns *InstancePtr)
{
	/* Enable all interrupt status except card interrupt initially */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_EN_OFFSET,
			SDIO_NORM_INTR_ALL_MASK & (~SDIO_INTR_CARD_MASK));

	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_ERR_INTR_STS_EN_OFFSET,
			SDIO_ERROR_INTR_ALL_MASK);

	/* Disable all interrupt signals by default. */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_SIG_EN_OFFSET, 0x0U);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_ERR_INTR_SIG_EN_OFFSET, 0x0U);

}

int32_t Sdio_Drv_LogDisable(SdioDrvIns *InstancePtr, uint8_t on_off)
{
	InstancePtr->logMask = on_off;
	return SDIO_SUCCESS;
}

void Sdio_Drv_printCmd(uint32_t Cmd)
{
    switch(Cmd)
    {
        case CMD0:
        {
            io_printf("========: send cmd CMD0========\r\n");
            break;
        }
        case CMD1:
        {
            io_printf("========: send cmd CMD1========\r\n");
            break;
        }
        case CMD2:
        {
            io_printf("========: send cmd CMD2========\r\n");
            break;
        }
        case CMD3:
        {
            io_printf("========: send cmd CMD3========\r\n");
            break;
        }
        case CMD4:
        {
            io_printf("========: send cmd CMD4========\r\n");
            break;
        }
        case CMD5:
        {
            io_printf("========: send cmd CMD5========\r\n");
            break;
        }  
        case CMD6:
        {
            io_printf("========: send cmd CMD6========\r\n");
            break;
        }
        case ACMD6:
        {
            io_printf("========: send cmd ACMD6========\r\n");
            break;
        }        
        case CMD7:
        {
            io_printf("========: send cmd CMD7========\r\n");
            break;
        }
        case CMD8:
        {
            io_printf("========: send cmd CMD8========\r\n");
            break;
        }
        case CMD9:
        {
            io_printf("========: send cmd CMD9========\r\n");
            break;
        }
        case CMD10:
        {
            io_printf("========: send cmd CMD10========\r\n");
            break;
        }
        case CMD11:
        {
            io_printf("========: send cmd CMD11========\r\n");
            break;
        }  
        case CMD12:
        {
            io_printf("========: send cmd CMD12========\r\n");
            break;
        }
        case ACMD13:
        {
            io_printf("========: send cmd ACMD13========\r\n");
            break;
        }        
        case CMD16:
        {
            io_printf("========: send cmd CMD16========\r\n");
            break;
        }
        case CMD17:
        {
            io_printf("========: send cmd CMD17========\r\n");
            break;
        }
        case CMD18:
        {
            io_printf("========: send cmd CMD18========\r\n");
            break;
        }
        case CMD19:
        {
            io_printf("========: send cmd CMD19========\r\n");
            break;
        }
        case CMD21:
        {
            io_printf("========: send cmd CMD21========\r\n");
            break;
        }  
        case CMD23:
        {
            io_printf("========: send cmd CMD23========\r\n");
            break;
        }
        case ACMD23:
        {
            io_printf("========: send cmd ACMD23========\r\n");
            break;
        }  
        
        case CMD24:
        {
            io_printf("========: send cmd CMD24========\r\n");
            break;
        }
        case CMD25:
        {
            io_printf("========: send cmd CMD25========\r\n");
            break;
        }
        case CMD32:
        {
            io_printf("========: send cmd CMD32========\r\n");
            break;
        }
        case CMD33:
        {
            io_printf("========: send cmd CMD33========\r\n");
            break;
        }
        case CMD35:
        {
            io_printf("========: send cmd CMD35========\r\n");
            break;
        }          
        case CMD36:
        {
            io_printf("========: send cmd CMD36========\r\n");
            break;
        }
        case CMD38:
        {
            io_printf("========: send cmd CMD38========\r\n");
            break;
        }
        case CMD41:
        {
            io_printf("========: send cmd CMD41========\r\n");
            break;
        }
        case ACMD41:
        {
            io_printf("========: send cmd ACMD41========\r\n");
            break;
        }        
        case ACMD42:
        {
            io_printf("========: send cmd ACMD42========\r\n");
            break;
        }
        case ACMD51:
        {
            io_printf("========: send cmd ACMD51========\r\n");
            break;
        }
        case CMD52:
        {
            io_printf("========: send cmd CMD52========\r\n");
            break;
        }
        case CMD53:
        {
            io_printf("========: send cmd CMD53========\r\n");
            break;
        }
        case CMD55:
        {
            io_printf("========: send cmd CMD55========\r\n");
            break;
        }
        case CMD58:
        {
            io_printf("========: send cmd CMD58========\r\n");
            break;
        }        
        default:
        {
            io_printf("========: send cmd CMD:%d========\r\n",Cmd);
            break;
        }
    }
    return;
}
/*****************************************************************************/
/**
* This function does SD command generation.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Cmd is the command to be sent.
* @param	Arg is the argument to be sent along with the command.
* 		This could be address or any other information
* @param	BlkCnt - Block count passed by the user.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 			is in progress or command or data inhibit is set
*
******************************************************************************/
int32_t Sdio_Drv_CmdTransfer(SdioDrvIns *InstancePtr, uint32_t Cmd, uint32_t Arg, uint32_t BlkCnt)
{
	uint32_t Timeout = 100000000U;
	uint32_t StatusReg;
	int32_t Status;
	uint32_t Mask;
	uint32_t PollMask;
#if CONFIG_SDIO_TC_SEM_WAIT
	uint8_t IrqWaitActive = 0U;
	uint16_t IrqErrMask = (uint16_t)SDIO_CMD_ERROR_INTR_MASK;
#endif

	/* u560: serialize concurrent CmdTransfer callers (see comment at file top). */
	Sdio_XferLock_Acquire();

	Sdio_Drv_ClkGateAcquire(InstancePtr);

        // Sdio_Drv_printCmd(Cmd);
	Status = Sdio_Drv_SetupCmd(InstancePtr, Arg, BlkCnt);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		io_printf("Sdio_Drv_CmdTransfer fail1\r\n");
		goto RETURN_PATH;
	}

	Mask = SDIO_INTR_ERR_MASK | SDIO_INTR_CC_MASK;
	if ((Cmd == CMD21) || (Cmd == CMD19)) {
		Mask = SDIO_INTR_ERR_MASK | SDIO_INTR_BRR_MASK;
		Timeout = SDIO_TUNING_CMD_TIMEOUT_US;
	}

#if CONFIG_SDIO_TC_SEM_WAIT
	if ((Cmd == CMD21) || (Cmd == CMD19)) {
		IrqErrMask = (uint16_t)SDIO_ERROR_INTR_ALL_MASK;
	}
	if (Sdio_Drv_BeginIrqWait(InstancePtr, (uint16_t)Mask,
			IrqErrMask) == SDIO_SUCCESS) {
		IrqWaitActive = 1U;
	}
	if (IrqWaitActive == 0U) {
	}

#endif

	Status = Sdio_Drv_SendCmd(InstancePtr, Cmd);

	if (Status != SDIO_SUCCESS) {
#if CONFIG_SDIO_TC_SEM_WAIT
		if (IrqWaitActive != 0U) {
			Sdio_Drv_EndIrqWait(InstancePtr);
		}
#endif
		Status = SDIO_FAILURE;
		io_printf("Sdio_Drv_CmdTransfer fail2\r\n");
		goto RETURN_PATH;
	}

#if CONFIG_SDIO_TC_SEM_WAIT
	if (IrqWaitActive != 0U) {
		Status = (int32_t)Sdio_Drv_WaitIrqEvent(InstancePtr, Timeout,
				&StatusReg);
		Sdio_Drv_EndIrqWait(InstancePtr);
	} else
#endif
	{
		/*
		 * Keep the legacy CMD53 polling fallback limited to command
		 * completion. Data errors belong to the transfer phase.
		 */
		PollMask = (Cmd == CMD53) ? SDIO_INTR_CC_MASK : Mask;
		Status = Sdio_WaitForEvents(InstancePtr->Config.BaseAddress +
				SDIO_NORM_INTR_STS_OFFSET, PollMask, PollMask,
				Timeout, &StatusReg);
	}

	if (Status != SDIO_SUCCESS) {
		uint16_t err_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET);
		uint16_t norm_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET);
		uint32_t psr_sts = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
				SDIO_PRES_STATE_OFFSET);
		uint16_t hc2_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_HOST_CTRL2_OFFSET);
		uint16_t clk_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_CLK_CTRL_OFFSET);
		uint16_t sig_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_SIG_EN_OFFSET);
		Status = SDIO_FAILURE;
		io_printf("Sdio_Drv_CmdTransfer fail3: Cmd=%lu err=0x%04x norm=0x%04x mask=0x%04lx psr=0x%08lx hc2=0x%04x clk=0x%04x sig=0x%04x\r\n",
			  (unsigned long)Cmd, (unsigned)err_sts, (unsigned)norm_sts,
			  (unsigned long)Mask, (unsigned long)psr_sts,
			  (unsigned)hc2_sts, (unsigned)clk_sts, (unsigned)sig_sts);
		/* u560: recover CMD line so subsequent transactions do not
		 * inherit a stuck INHIBIT_CMD or stale status bits. */
		(void)Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_CMD_LINE_MASK);
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET, SDIO_NORM_INTR_ALL_MASK);
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET, SDIO_ERROR_INTR_ALL_MASK);
		goto RETURN_PATH;
    }

	if (((Cmd == CMD21) || (Cmd == CMD19)) && (StatusReg & SDIO_INTR_BRR_MASK)) {
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET, SDIO_INTR_BRR_MASK);
	}
	if ((StatusReg & SDIO_INTR_ERR_MASK) != 0) {
		uint16_t err_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET);
		uint16_t norm_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET);
		uint16_t clk_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_CLK_CTRL_OFFSET);
		uint32_t resp0 = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
				SDIO_RESP0_OFFSET);
		uint32_t psr = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
				SDIO_PRES_STATE_OFFSET);
		uint32_t xfer = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
				SDIO_XFER_MODE_OFFSET);
		uint16_t hc2 = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_HOST_CTRL2_OFFSET);
		uint8_t hc1 = Sdio_ReadReg8(InstancePtr->Config.BaseAddress,
				SDIO_HOST_CTRL1_OFFSET);

		Status = (int32_t)err_sts;
		io_printf("Sdio_Drv_CmdTransfer fail4: Cmd=%lu err=0x%04x "
			  "norm=0x%04x clk=0x%04x resp0=0x%08lx\r\n",
			  (unsigned long)(Cmd >> 8U), (unsigned)err_sts,
			  (unsigned)norm_sts, (unsigned)clk_sts,
			  (unsigned long)resp0);
		/* Capture bus state before clearing the error or resetting CMD. */
		io_printf("[sdio_cmd_error] arg=0x%08lx psr=0x%08lx "
			  "xfer=0x%08lx hc1=0x%02x hc2=0x%04x gate=%u\r\n",
			  (unsigned long)Arg, (unsigned long)psr,
			  (unsigned long)xfer, (unsigned)hc1, (unsigned)hc2,
			  (unsigned)Sdio_Drv_ClkGateMatch(InstancePtr));
		if (((uint32_t)Status & ~SDIO_INTR_ERR_CT_MASK) == 0U) {
			Status = SDIO_CT_ERROR;
		}

		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET,
				SDIO_ERROR_INTR_ALL_MASK);
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET,
				SDIO_INTR_ERR_MASK | SDIO_INTR_CC_MASK);
		(void)Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_CMD_LINE_MASK);
		goto RETURN_PATH;
	}

	/* Write to clear bit */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET,
			SDIO_INTR_CC_MASK);

	Status = SDIO_SUCCESS;
RETURN_PATH:
		if (BlkCnt == 0U) {
			Sdio_Drv_ClkGateRelease(InstancePtr);
		}
		Sdio_XferLock_Release();
		return Status;

}

/*****************************************************************************/
/**
* This function is used to check if the transfer is completed successfully.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CheckTransferDone(SdioDrvIns *InstancePtr)
{
	uint32_t Timeout = 10000000U;
	uint32_t StatusReg;
	int32_t Status;

	/*
	* Wait for transfer complete or transfer error.
	* Prefer TC/ERR interrupt notification in task context and fall back
	* to polling when interrupt wait is unavailable.
	*/
	#if CONFIG_SDIO_TC_SEM_WAIT
	Status = Sdio_Drv_WaitTransferDoneEvent(InstancePtr, Timeout,
									&StatusReg);
	#else
	uint32_t Mask = SDIO_INTR_ERR_MASK | SDIO_INTR_TC_MASK;

	Status = Sdio_WaitForEvents(InstancePtr->Config.BaseAddress + SDIO_NORM_INTR_STS_OFFSET,
					Mask, Mask, Timeout, &StatusReg);
	#endif
	if (Status != SDIO_SUCCESS) {
		uint16_t norm_now = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_NORM_INTR_STS_OFFSET);
		uint16_t err_now  = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_ERR_INTR_STS_OFFSET);
		uint32_t psr_now  = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_PRES_STATE_OFFSET);
		uint16_t hc2_now  = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET);
		uint8_t hc1_now   = Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET);
		uint16_t blk_sz   = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_SIZE_OFFSET);
		uint16_t blk_cnt  = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_CNT_OFFSET);
		uint32_t xfer_cmd = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_XFER_MODE_OFFSET);
		uint16_t adma_err = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_ADMA_ERR_STS_OFFSET);
		uint32_t adma_lo  = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_OFFSET);
		uint32_t adma_hi  = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_EXT_OFFSET);
		io_printf("[sdio_tc] TransferDone timeout: norm=0x%04x err=0x%04x psr=0x%08lx hc1=0x%02x hc2=0x%04x blk_sz=0x%04x blk_cnt=%u xfer=0x%08lx adma_err=0x%04x adma=0x%08lx:%08lx tm=0x%04lx\n",
		          (unsigned)norm_now, (unsigned)err_now, (unsigned long)psr_now,
		          (unsigned)hc1_now, (unsigned)hc2_now, (unsigned)blk_sz,
		          (unsigned)blk_cnt, (unsigned long)xfer_cmd, (unsigned)adma_err,
		          (unsigned long)adma_hi, (unsigned long)adma_lo,
		          (unsigned long)InstancePtr->TransferMode);
		/* Release DAT inhibit so a failed transfer does not block all later I/O. */
		(void)Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_DAT_LINE_MASK);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((StatusReg & SDIO_INTR_ERR_MASK) != 0) {
		uint16_t err_now = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_ERR_INTR_STS_OFFSET);
		uint16_t norm_now = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_NORM_INTR_STS_OFFSET);
		uint32_t psr_now  = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_PRES_STATE_OFFSET);
		uint16_t hc2_now  = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET);
		uint8_t hc1_now   = Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET);
		uint16_t blk_sz   = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_SIZE_OFFSET);
		uint16_t blk_cnt  = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_CNT_OFFSET);
		uint32_t xfer_cmd = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_XFER_MODE_OFFSET);
		uint16_t adma_err = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_ADMA_ERR_STS_OFFSET);
		uint32_t adma_lo  = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_OFFSET);
		uint32_t adma_hi  = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_EXT_OFFSET);
		io_printf("[sdio_tc] TransferDone error: StatusReg=0x%08lx norm=0x%04x err=0x%04x psr=0x%08lx hc1=0x%02x hc2=0x%04x blk_sz=0x%04x blk_cnt=%u xfer=0x%08lx adma_err=0x%04x adma=0x%08lx:%08lx tm=0x%04lx\n",
		          (unsigned long)StatusReg, (unsigned)norm_now, (unsigned)err_now,
		          (unsigned long)psr_now, (unsigned)hc1_now, (unsigned)hc2_now,
		          (unsigned)blk_sz, (unsigned)blk_cnt, (unsigned long)xfer_cmd,
		          (unsigned)adma_err, (unsigned long)adma_hi, (unsigned long)adma_lo,
		          (unsigned long)InstancePtr->TransferMode);
		/* Write to clear error bits */
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET,
				SDIO_ERROR_INTR_ALL_MASK);
		/* Release DAT inhibit so a failed transfer does not block all later I/O. */
		(void)Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_DAT_LINE_MASK);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Write to clear bit */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET, SDIO_INTR_TC_MASK);

	Status = SDIO_SUCCESS;

RETURN_PATH:
	Sdio_Drv_ClkGateRelease(InstancePtr);
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to check if the CMD/DATA bus is idle or not.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Value is to selct Cmd bus or Dat bus
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CheckBusIdle(SdioDrvIns *InstancePtr, uint32_t Value)
{
	uint32_t Timeout = 10000000U;
	uint32_t PresentStateReg;
	int32_t Status;

	PresentStateReg = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
			SDIO_PRES_STATE_OFFSET);
	/* Check for Card Present */
	if ((PresentStateReg & SDIO_PSR_CARD_INSRT_MASK) != 0U) {
		/* Check for SD idle */
		Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_PRES_STATE_OFFSET,
				Value, 0U, Timeout);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH ;
		}
	}
	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function frames the Command register for a particular command.
* Note that this generates only the command register value i.e.
* the upper 16 bits of the transfer mode and command register.
* This value is already shifted to be upper 16 bits and can be directly
* OR'ed with transfer mode register value.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Cmd is the Command to be sent.
*
* @return	Command register value complete with response type and
* 		data, CRC and index related flags.
*
******************************************************************************/
uint32_t Sdio_Drv_FrameCmd(SdioDrvIns *InstancePtr, uint32_t Cmd)
{
	uint32_t RetVal;

	RetVal = Cmd;

	switch(Cmd) {
	case CMD0:
		RetVal |= RESP_NONE;
		break;
	case CMD1:
		RetVal |= RESP_R3;
		break;
	case CMD2:
		RetVal |= RESP_R2;
		break;
	case CMD3:
		if (InstancePtr->CardType == SDIO_CARD_SD) {
			RetVal |= RESP_R6;
		} else {
			RetVal |= RESP_R1;
		}
		break;
	case CMD4:
		RetVal |= RESP_NONE;
		break;
	case CMD5:
		if (InstancePtr->CardType == SDIO_CARD_SDIO) {
			RetVal |= RESP_R4;
		} else {
			RetVal |= RESP_R1B;
		}
		break;
	case CMD6:
		if (InstancePtr->CardType == SDIO_CARD_SD) {
			RetVal |= RESP_R1 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		} else {
			RetVal |= RESP_R1B;
		}
		break;
	case ACMD6:
		RetVal |= RESP_R1;
		break;
	case CMD7:
		RetVal |= RESP_R1;
		break;
	case CMD8:
		if (InstancePtr->CardType == SDIO_CARD_SD) {
			RetVal |= RESP_R1;
		} else {
			RetVal |= RESP_R1 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		}
		break;
	case CMD9:
		RetVal |= RESP_R2;
		break;
	case CMD11:
	case CMD10:
	case CMD12:
		RetVal |= RESP_R1;
		break;
	case ACMD13:
		RetVal |= RESP_R1 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		break;
	case CMD16:
		RetVal |= RESP_R1;
		break;
	case CMD17:
	case CMD18:
	case CMD19:
	case CMD21:
		RetVal |= RESP_R1 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		break;
	case CMD23:
	case ACMD23:
	case CMD24:
	case CMD25:
		RetVal |= RESP_R1 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		break;
	case CMD32:
	case CMD33:
	case CMD35:
	case CMD36:
		RetVal |= RESP_R1;
		break;
	case CMD38:
		RetVal |= RESP_R1B;
		break;
	case ACMD41:
		RetVal |= RESP_R3;
		break;
	case ACMD42:
		RetVal |= RESP_R1;
		break;
	case ACMD51:
		RetVal |= RESP_R1 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		break;
	case CMD52:
		RetVal |= RESP_R5;
		break;
	case CMD53:
		RetVal |= RESP_R5 | (uint32_t)SDIO_DAT_PRESENT_SEL_MASK;
		break;
	case CMD55:
		RetVal |= RESP_R1;
		break;
	case CMD58:
		break;
	default :
		RetVal |= Cmd;
		break;
	}

	return RetVal;
}


void   Sdio_Drv_changeInputClock(SdioDrvIns *InstancePtr, uint32_t inputClk)
{

	InstancePtr->Config.InputClockHz =  inputClk;
}
