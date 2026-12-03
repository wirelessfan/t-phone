/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : crash_diag.c
Description : AP assertion and exception diagnostics.
History:
***************************************************************************/

#include <stdint.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#ifndef ENABLE_U560_USB
#define ENABLE_U560_USB 0
#endif

#include "bsp_uart.h"
#include "u560_addr.h"
#include "ap_crash_store.h"
#include "crash_diag.h"
#include "u560_crashdump.h"
#include "sys_monitor.h"
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "ap_sleep_ctrl.h"
#endif

#ifndef ENABLE_U560_CONTROL_PLANE
#define ENABLE_U560_CONTROL_PLANE 0
#endif

#if (ENABLE_U560_USB == 1)
#include "usb_cdc_handle.h"
#endif

static volatile uint32_t s_crash_in_progress;
static int s_crash_report_active;
static int s_crash_report_only;
volatile u560_crash_snapshot_t g_u560_crash_snapshot;
static char s_minidump_line[96];
static char s_minidump_output[1024];
static TaskStatus_t s_minidump_tasks[16];

static int prvFramePointerLooksValid(uintptr_t frame_pointer);
static void prvPrintSystemRegisters(void);
static void prvPrintFaultRegisters(void);
static void prvPrintExceptionFrame(const u560_exception_frame_t *frame);
static void prvPrintSoftwareFrame(const u560_software_frame_t *frame);


#define U560_APP_DRAM_START        ((uintptr_t)U560_AP_LOAD_ADDR)
#define U560_APP_DRAM_END          ((uintptr_t)(U560_AP_DRAM_BASE + U560_AP_DRAM_SIZE))
#define U560_BACKTRACE_MAX_DEPTH   10u
#define U560_MINIDUMP_MAX_ARGS     4u
#define U560_MINIDUMP_MAX_WORDS    64u
#define U560_MINIDUMP_MAX_TASKS    ((UBaseType_t)(sizeof(s_minidump_tasks) / sizeof(s_minidump_tasks[0])))
#define U560_GIC_CPU_INTERFACE_BASE \
    ((uintptr_t)configINTERRUPT_CONTROLLER_BASE_ADDRESS + \
     (uintptr_t)configINTERRUPT_CONTROLLER_CPU_INTERFACE_OFFSET)

extern void * volatile pxCurrentTCB;
extern volatile uint32_t ulPortInterruptNesting;
extern volatile uint32_t ulPortYieldRequired;
extern volatile uint32_t ulCriticalNesting;

typedef struct
{
    volatile StackType_t *pxTopOfStack;
#if ( portUSING_MPU_WRAPPERS == 1 )
    xMPU_SETTINGS xMPUSettings;
#endif
    ListItem_t xStateListItem;
    ListItem_t xEventListItem;
    UBaseType_t uxPriority;
    StackType_t *pxStack;
    char pcTaskName[ configMAX_TASK_NAME_LEN ];
#if ( ( portSTACK_GROWTH > 0 ) || ( configRECORD_STACK_HIGH_ADDRESS == 1 ) )
    StackType_t *pxEndOfStack;
#endif
#if ( portCRITICAL_NESTING_IN_TCB == 1 )
    UBaseType_t uxCriticalNesting;
#endif
#if ( configUSE_TRACE_FACILITY == 1 )
    UBaseType_t uxTCBNumber;
    UBaseType_t uxTaskNumber;
#endif
#if ( configUSE_MUTEXES == 1 )
    UBaseType_t uxBasePriority;
    UBaseType_t uxMutexesHeld;
#endif
} u560_tcb_view_t;

static void prvEnterFatalPollingMode(void)
{
    volatile uint32_t *const gicc_ctlr = (volatile uint32_t *)U560_GIC_CPU_INTERFACE_BASE;

    /*
     * The USB crash path explicitly polls the controller, so normal GIC IRQs
     * must not be able to schedule another task while it owns crash state.
     * FreeRTOS critical exits only adjust GICC_PMR and cannot re-enable this
     * CPU interface.
     */
    *gicc_ctlr = 0u;
    __asm volatile("dsb sy\n\tisb" : : : "memory");

    /* Keep nested FreeRTOS critical sections above the fatal baseline. */
    vPortEnterCritical();
}

static void prvCrashIdleForever(void)
{
    for (;;)
    {
#if (ENABLE_U560_USB == 1)
        if (u560_crashdump_usb_poll_enabled() != 0)
        {
            u560_usb_crash_poll_once();
            continue;
        }
#endif
        __asm volatile("wfi");
    }
}

static inline uint32_t prvReadCPSR(void)
{
    uint32_t value;

    __asm volatile("mrs %0, cpsr" : "=r"(value));
    return value;
}

static inline uint32_t prvReadSCTLR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(value));
    return value;
}

static inline uint32_t prvReadACTLR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c1, c0, 1" : "=r"(value));
    return value;
}

static inline uint32_t prvReadVBAR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c12, c0, 0" : "=r"(value));
    return value;
}

static inline uint32_t prvReadDFSR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(value));
    return value;
}

static inline uint32_t prvReadIFSR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c5, c0, 1" : "=r"(value));
    return value;
}

static inline uint32_t prvReadADFSR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c5, c1, 0" : "=r"(value));
    return value;
}

static inline uint32_t prvReadAIFSR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c5, c1, 1" : "=r"(value));
    return value;
}

static inline uint32_t prvReadDFAR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(value));
    return value;
}

static inline uint32_t prvReadIFAR(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c6, c0, 2" : "=r"(value));
    return value;
}

static inline uint32_t prvReadSP(void)
{
    uint32_t value;

    __asm volatile("mov %0, sp" : "=r"(value));
    return value;
}

static inline uint32_t prvReadLR(void)
{
    uint32_t value;

    __asm volatile("mov %0, lr" : "=r"(value));
    return value;
}

static void prvCaptureCrashSnapshot(uint32_t kind,
                                    uintptr_t caller,
                                    uintptr_t frame_pointer,
                                    const u560_exception_frame_t *frame,
                                    const u560_software_frame_t *software)
{
    volatile u560_crash_snapshot_t *snapshot = &g_u560_crash_snapshot;

    if (s_crash_in_progress != 0u)
    {
        if (s_crash_in_progress == 1u)
        {
            static const char message[] = "\n=== U560 FATAL (re-entered) ===\n";
            s_crash_in_progress = 2u;
            bsp_uart_write_raw(message, sizeof(message) - 1u);
        }
        prvCrashIdleForever();
    }
    s_crash_in_progress = 1u;

    prvEnterFatalPollingMode();

    snapshot->magic = U560_CRASH_SNAPSHOT_MAGIC;
    snapshot->version = U560_CRASH_SNAPSHOT_VERSION;
    snapshot->kind = kind;
    snapshot->flags = 0u;
    snapshot->current_pc = (uint32_t)caller;
    snapshot->current_fp = (uint32_t)frame_pointer;
    snapshot->current_sp = prvReadSP();
    snapshot->current_lr = prvReadLR();
    snapshot->current_cpsr = prvReadCPSR();
    snapshot->replay_pc = (uint32_t)caller;
    snapshot->replay_fp = (uint32_t)frame_pointer;
    snapshot->replay_sp = (uint32_t)frame_pointer;
    snapshot->replay_lr = 0u;
    snapshot->replay_cpsr = snapshot->current_cpsr;
    snapshot->previous_frame = 0u;
    snapshot->next_return_address = 0u;
    snapshot->software_frame = (u560_software_frame_t){0};
    snapshot->fault_dfsr = prvReadDFSR();
    snapshot->fault_dfar = prvReadDFAR();
    snapshot->fault_adfsr = prvReadADFSR();
    snapshot->fault_ifsr = prvReadIFSR();
    snapshot->fault_ifar = prvReadIFAR();
    snapshot->fault_aifsr = prvReadAIFSR();
    snapshot->fault_mode = snapshot->current_cpsr & 0x1Fu;
    snapshot->fault_address = snapshot->fault_dfar;

    if (prvFramePointerLooksValid(frame_pointer))
    {
        snapshot->previous_frame = (uint32_t)(((const uintptr_t *)frame_pointer)[-1]);
        snapshot->next_return_address = (uint32_t)(((const uintptr_t *)frame_pointer)[0]);
        snapshot->replay_lr = snapshot->next_return_address;
    }

    if (frame != (const u560_exception_frame_t *)0)
    {
        snapshot->exception_frame = *frame;
        snapshot->replay_pc = frame->pc;
        snapshot->replay_fp = frame->r[11];
        snapshot->replay_sp = frame->sp;
        snapshot->replay_lr = frame->lr;
        snapshot->replay_cpsr = frame->spsr;
        snapshot->flags |= 0x1u;
        snapshot->fault_mode = frame->spsr & 0x1Fu;
        snapshot->fault_address = (frame->kind == U560_EXCEPTION_PREFETCH_ABORT)
            ? snapshot->fault_ifar : snapshot->fault_dfar;
    }
    else
    {
        u560_exception_frame_t zero_frame = {0};
        snapshot->exception_frame = zero_frame;
    }

    if (software != (const u560_software_frame_t *)0)
    {
        snapshot->software_frame = *software;
        snapshot->replay_pc = software->pc;
        snapshot->replay_fp = frame_pointer;
        snapshot->replay_sp = software->sp;
        snapshot->replay_lr = software->lr;
        snapshot->replay_cpsr = software->cpsr;
        snapshot->fault_mode = software->cpsr & 0x1Fu;
        snapshot->fault_address = (snapshot->fault_dfsr != 0u || snapshot->fault_adfsr != 0u)
            ? snapshot->fault_dfar : snapshot->fault_ifar;
        snapshot->flags |= 0x2u;
    }
}

static void prvWriteChar(char ch)
{
    if (s_crash_report_active != 0)
    {
        u560_ap_crash_store_putc(ch);
    }
    if (s_crash_report_only == 0)
    {
        bsp_uart_putc((unsigned char)ch);
    }
}

static void prvWriteString(const char *str)
{
    if (str == (const char *)0)
    {
        return;
    }

    while (*str != '\0')
    {
        prvWriteChar(*str++);
    }
}

static void prvWriteHex32(uint32_t value)
{
    static const char hex[] = "0123456789ABCDEF";
    int shift;

    prvWriteString("0x");
    for (shift = 28; shift >= 0; shift -= 4)
    {
        prvWriteChar(hex[(value >> shift) & 0xFu]);
    }
}

static void prvWriteDec(uint32_t value)
{
    char buf[11];
    int i = 0;

    if (value == 0u)
    {
        prvWriteChar('0');
        return;
    }

    while (value != 0u)
    {
        buf[i++] = (char)('0' + (value % 10u));
        value /= 10u;
    }

    while (i > 0)
    {
        prvWriteChar(buf[--i]);
    }
}

static int prvAddressInRange(uintptr_t addr, uintptr_t base, uintptr_t end)
{
    return (addr >= base) && (addr < end);
}

static int prvCrashRamSpanLooksSafe(uintptr_t addr, size_t size)
{
    return ((addr & 3u) == 0u) && (addr >= U560_APP_DRAM_START) &&
           (addr < U560_APP_DRAM_END) && (size <= U560_APP_DRAM_END - addr);
}

static int prvAddressSpanLooksSafe(uintptr_t addr, size_t size_bytes)
{
    uintptr_t end_addr;

    if (size_bytes == 0u)
    {
        return 0;
    }

    end_addr = addr + (uintptr_t)size_bytes;
    if (end_addr < addr)
    {
        return 0;
    }

    if (prvAddressInRange(addr, (uintptr_t)U560_AP_DRAM_BASE, (uintptr_t)(U560_AP_DRAM_BASE + U560_AP_DRAM_SIZE)) &&
        (end_addr <= (uintptr_t)(U560_AP_DRAM_BASE + U560_AP_DRAM_SIZE)))
    {
        return 1;
    }

    if (prvAddressInRange(addr, (uintptr_t)U560_TOPRAM_SHARED_BASE, (uintptr_t)U560_TOPRAM_SHARED_END) &&
        (end_addr <= (uintptr_t)U560_TOPRAM_SHARED_END))
    {
        return 1;
    }

    if (prvAddressInRange(addr, (uintptr_t)U560_RTT_NC_BASE, (uintptr_t)U560_RTT_NC_END) &&
        (end_addr <= (uintptr_t)U560_RTT_NC_END))
    {
        return 1;
    }

    if (prvAddressInRange(addr, (uintptr_t)U560_TRACE_SHARE_BASE, (uintptr_t)U560_TRACE_SHARE_END) &&
        (end_addr <= (uintptr_t)U560_TRACE_SHARE_END))
    {
        return 1;
    }

    if (prvAddressInRange(addr, (uintptr_t)U560_LLRAM_BASE, (uintptr_t)(U560_LLRAM_BASE + U560_LLRAM_SIZE)) &&
        (end_addr <= (uintptr_t)(U560_LLRAM_BASE + U560_LLRAM_SIZE)))
    {
        return 1;
    }

    if (prvAddressInRange(addr, (uintptr_t)U560_PERIPH_BASE, (uintptr_t)(U560_PERIPH_BASE + U560_PERIPH_SIZE)) &&
        (end_addr <= (uintptr_t)(U560_PERIPH_BASE + U560_PERIPH_SIZE)))
    {
        return 1;
    }

    return 0;
}

static void prvCopyVolatileBytes(void *dst, const volatile void *src, size_t size_bytes)
{
    size_t i;
    uint8_t *dst_bytes = (uint8_t *)dst;
    const volatile uint8_t *src_bytes = (const volatile uint8_t *)src;

    for (i = 0u; i < size_bytes; i++)
    {
        dst_bytes[i] = src_bytes[i];
    }
}

static int prvParseUint32(const char *text, uint32_t *value_out)
{
    char *end_ptr;
    unsigned long value;

    if ((text == (const char *)0) || (*text == '\0') || (value_out == (uint32_t *)0))
    {
        return 0;
    }

    value = strtoul(text, &end_ptr, 0);
    if ((end_ptr == text) || (*end_ptr != '\0'))
    {
        return 0;
    }

    *value_out = (uint32_t)value;
    return 1;
}

static uint32_t prvClampWordCount(uint32_t word_count)
{
    if (word_count == 0u)
    {
        return 16u;
    }

    if (word_count > U560_MINIDUMP_MAX_WORDS)
    {
        return U560_MINIDUMP_MAX_WORDS;
    }

    return word_count;
}

static uint32_t prvTokenizeArgs(char *line, char **argv, uint32_t max_args)
{
    uint32_t argc = 0u;
    char *cursor = line;

    while ((*cursor != '\0') && (argc < max_args))
    {
        while ((*cursor == ' ') || (*cursor == '\t'))
        {
            cursor++;
        }

        if (*cursor == '\0')
        {
            break;
        }

        argv[argc++] = cursor;

        while ((*cursor != '\0') && (*cursor != ' ') && (*cursor != '\t'))
        {
            cursor++;
        }

        if (*cursor == '\0')
        {
            break;
        }

        *cursor++ = '\0';
    }

    return argc;
}

static void prvPrintMemoryWords(uintptr_t address, uint32_t word_count)
{
    uint32_t remaining = prvClampWordCount(word_count);
    uintptr_t cursor = address;

    if ((cursor & 0x3u) != 0u)
    {
        prvWriteString("md: address must be 4-byte aligned\n");
        return;
    }

    while (remaining != 0u)
    {
        uint32_t line_words = (remaining > 4u) ? 4u : remaining;
        uint32_t values[4] = {0u, 0u, 0u, 0u};
        uint32_t i;

        if (!prvAddressSpanLooksSafe(cursor, (size_t)line_words * sizeof(uint32_t)))
        {
            prvWriteString("md: address outside known mapped ranges: ");
            prvWriteHex32((uint32_t)cursor);
            prvWriteChar('\n');
            return;
        }

        for (i = 0u; i < line_words; i++)
        {
            values[i] = ((const volatile uint32_t *)cursor)[i];
        }

        prvWriteHex32((uint32_t)cursor);
        prvWriteString(":");
        for (i = 0u; i < line_words; i++)
        {
            prvWriteChar(' ');
            prvWriteHex32(values[i]);
        }
        prvWriteChar('\n');

        cursor += (uintptr_t)line_words * sizeof(uint32_t);
        remaining -= line_words;
    }
}

static void prvPrintCrashSnapshotState(void)
{
    volatile const u560_crash_snapshot_t *snapshot = &g_u560_crash_snapshot;

    prvWriteString("snapshot magic=");
    prvWriteHex32(snapshot->magic);
    prvWriteString(" ver=");
    prvWriteHex32(snapshot->version);
    prvWriteString(" kind=");
    prvWriteDec(snapshot->kind);
    prvWriteString(" flags=");
    prvWriteHex32(snapshot->flags);
    prvWriteChar('\n');

    prvWriteString("current pc=");
    prvWriteHex32(snapshot->current_pc);
    prvWriteString(" fp=");
    prvWriteHex32(snapshot->current_fp);
    prvWriteString(" sp=");
    prvWriteHex32(snapshot->current_sp);
    prvWriteString(" lr=");
    prvWriteHex32(snapshot->current_lr);
    prvWriteString(" cpsr=");
    prvWriteHex32(snapshot->current_cpsr);
    prvWriteChar('\n');

    prvWriteString("replay  pc=");
    prvWriteHex32(snapshot->replay_pc);
    prvWriteString(" fp=");
    prvWriteHex32(snapshot->replay_fp);
    prvWriteString(" sp=");
    prvWriteHex32(snapshot->replay_sp);
    prvWriteString(" lr=");
    prvWriteHex32(snapshot->replay_lr);
    prvWriteString(" cpsr=");
    prvWriteHex32(snapshot->replay_cpsr);
    prvWriteChar('\n');

    prvWriteString("frames  prev=");
    prvWriteHex32(snapshot->previous_frame);
    prvWriteString(" next_ra=");
    prvWriteHex32(snapshot->next_return_address);
    prvWriteChar('\n');

    if ((snapshot->flags & 0x1u) != 0u)
    {
        u560_exception_frame_t frame_copy = snapshot->exception_frame;
        prvPrintExceptionFrame(&frame_copy);
    }
    if ((snapshot->flags & 0x2u) != 0u)
    {
        u560_software_frame_t software_copy = snapshot->software_frame;
        prvPrintSoftwareFrame(&software_copy);
    }
    prvWriteString("fault dfsr=");
    prvWriteHex32(snapshot->fault_dfsr);
    prvWriteString(" dfar=");
    prvWriteHex32(snapshot->fault_dfar);
    prvWriteString(" ifsr=");
    prvWriteHex32(snapshot->fault_ifsr);
    prvWriteString(" ifar=");
    prvWriteHex32(snapshot->fault_ifar);
    prvWriteString(" mode=");
    prvWriteHex32(snapshot->fault_mode);
    prvWriteString(" address=");
    prvWriteHex32(snapshot->fault_address);
    prvWriteChar('\n');
}

static int prvReadCurrentTcbView(u560_tcb_view_t *view_out, uintptr_t *tcb_addr_out)
{
    uintptr_t tcb_addr = (uintptr_t)pxCurrentTCB;

    if ((view_out == (u560_tcb_view_t *)0) || (tcb_addr_out == (uintptr_t *)0))
    {
        return 0;
    }

    if ((tcb_addr == 0u) ||
        ((s_crash_report_only != 0) ? !prvCrashRamSpanLooksSafe(tcb_addr, sizeof(*view_out)) :
         !prvAddressSpanLooksSafe(tcb_addr, sizeof(*view_out))))
    {
        return 0;
    }

    prvCopyVolatileBytes(view_out, (const volatile void *)tcb_addr, sizeof(*view_out));
    *tcb_addr_out = tcb_addr;
    return 1;
}

static int prvReadTcbViewByAddr(uintptr_t tcb_addr, u560_tcb_view_t *view_out)
{
    if ((view_out == (u560_tcb_view_t *)0) ||
        (tcb_addr == 0u) ||
        !prvAddressSpanLooksSafe(tcb_addr, sizeof(*view_out)))
    {
        return 0;
    }

    prvCopyVolatileBytes(view_out, (const volatile void *)tcb_addr, sizeof(*view_out));
    return 1;
}

static char prvTaskStateChar(eTaskState state)
{
    switch (state)
    {
    case eRunning:
        return 'R';
    case eReady:
        return 'Y';
    case eBlocked:
        return 'B';
    case eSuspended:
        return 'S';
    case eDeleted:
        return 'D';
    case eInvalid:
    default:
        return '?';
    }
}

static void prvPrintTaskListState(void)
{
    UBaseType_t total_tasks;
    UBaseType_t captured;
    UBaseType_t i;
    uintptr_t current_sp = (uintptr_t)g_u560_crash_snapshot.current_sp;
    uintptr_t replay_sp = (uintptr_t)g_u560_crash_snapshot.replay_sp;

    memset(s_minidump_tasks, 0, sizeof(s_minidump_tasks));
    total_tasks = uxTaskGetNumberOfTasks();
    captured = total_tasks;
    if (captured > U560_MINIDUMP_MAX_TASKS)
    {
        captured = U560_MINIDUMP_MAX_TASKS;
    }

    captured = uxTaskGetSystemState(s_minidump_tasks, captured, (uint32_t *)0);

    prvWriteString("tasks captured=");
    prvWriteDec(captured);
    prvWriteString(" total=");
    prvWriteDec(total_tasks);
    if (captured == U560_MINIDUMP_MAX_TASKS)
    {
        prvWriteString(" clipped");
    }
    prvWriteChar('\n');

    for (i = 0u; i < captured; i++)
    {
        const TaskStatus_t *status = &s_minidump_tasks[i];
        u560_tcb_view_t tcb_view;
        uintptr_t stack_top = 0u;
        uintptr_t stack_base = (uintptr_t)status->pxStackBase;
        uintptr_t stack_end = 0u;
        int owns_current = 0;
        int owns_replay = 0;

        if (prvReadTcbViewByAddr((uintptr_t)status->xHandle, &tcb_view))
        {
            stack_top = (uintptr_t)tcb_view.pxTopOfStack;
#if ( ( portSTACK_GROWTH > 0 ) || ( configRECORD_STACK_HIGH_ADDRESS == 1 ) )
            stack_end = (uintptr_t)tcb_view.pxEndOfStack;
#endif
        }

        if ((stack_base != 0u) && (stack_end != 0u))
        {
            owns_current = (current_sp >= stack_base) && (current_sp <= stack_end);
            owns_replay = (replay_sp >= stack_base) && (replay_sp <= stack_end);
        }

        prvWriteString("task ");
        prvWriteDec(i);
        prvWriteString(": ");
        prvWriteString((status->pcTaskName != (const char *)0) ? status->pcTaskName : "?");
        prvWriteString(" state=");
        prvWriteChar(prvTaskStateChar(status->eCurrentState));
        prvWriteString(" prio=");
        prvWriteDec((uint32_t)status->uxCurrentPriority);
        prvWriteString(" hwm=");
        prvWriteDec((uint32_t)status->usStackHighWaterMark);
        prvWriteString(" base=");
        prvWriteHex32((uint32_t)stack_base);
        prvWriteString(" top=");
        prvWriteHex32((uint32_t)stack_top);
        prvWriteString(" end=");
        prvWriteHex32((uint32_t)stack_end);
        if (owns_current)
        {
            prvWriteString(" [current_sp]");
        }
        if (owns_replay)
        {
            prvWriteString(" [replay_sp]");
        }
        prvWriteChar('\n');
    }
}

static void prvPrintTcbState(void)
{
    u560_tcb_view_t tcb_view;
    uintptr_t tcb_addr = 0u;
    char task_name[configMAX_TASK_NAME_LEN + 1u];
    size_t i;

    prvWriteString("pxCurrentTCB=");
    prvWriteHex32((uint32_t)(uintptr_t)pxCurrentTCB);
    prvWriteString(" irq_nest=");
    prvWriteDec(ulPortInterruptNesting);
    prvWriteString(" critical=");
    prvWriteDec(ulCriticalNesting);
    prvWriteString(" yield=");
    prvWriteDec(ulPortYieldRequired);
    prvWriteChar('\n');

    if (!prvReadCurrentTcbView(&tcb_view, &tcb_addr))
    {
        prvWriteString("tcb: unavailable or unsafe to read\n");
        return;
    }

    for (i = 0u; i < configMAX_TASK_NAME_LEN; i++)
    {
        task_name[i] = tcb_view.pcTaskName[i];
        if (task_name[i] == '\0')
        {
            break;
        }
    }
    task_name[configMAX_TASK_NAME_LEN] = '\0';
    if ((configMAX_TASK_NAME_LEN != 0u) && (task_name[configMAX_TASK_NAME_LEN - 1u] != '\0'))
    {
        task_name[configMAX_TASK_NAME_LEN] = '\0';
    }

    prvWriteString("tcb addr=");
    prvWriteHex32((uint32_t)tcb_addr);
    prvWriteString(" name=");
    prvWriteString(task_name);
    prvWriteChar('\n');

    prvWriteString("tcb top=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.pxTopOfStack);
    prvWriteString(" stack_base=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.pxStack);
#if ( ( portSTACK_GROWTH > 0 ) || ( configRECORD_STACK_HIGH_ADDRESS == 1 ) )
    prvWriteString(" stack_end=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.pxEndOfStack);
#endif
    prvWriteChar('\n');

    prvWriteString("tcb prio=");
    prvWriteDec((uint32_t)tcb_view.uxPriority);
#if ( configUSE_TRACE_FACILITY == 1 )
    prvWriteString(" tcb_num=");
    prvWriteDec((uint32_t)tcb_view.uxTCBNumber);
    prvWriteString(" task_num=");
    prvWriteDec((uint32_t)tcb_view.uxTaskNumber);
#endif
#if ( configUSE_MUTEXES == 1 )
    prvWriteString(" base_prio=");
    prvWriteDec((uint32_t)tcb_view.uxBasePriority);
    prvWriteString(" mutexes=");
    prvWriteDec((uint32_t)tcb_view.uxMutexesHeld);
#endif
    prvWriteChar('\n');

    prvWriteString("state list owner=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.xStateListItem.pvOwner);
    prvWriteString(" container=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.xStateListItem.pvContainer);
    prvWriteChar('\n');

    prvWriteString("event list owner=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.xEventListItem.pvOwner);
    prvWriteString(" container=");
    prvWriteHex32((uint32_t)(uintptr_t)tcb_view.xEventListItem.pvContainer);
    prvWriteChar('\n');
}

static void prvPrintStackWords(uintptr_t address)
{
    if ((s_crash_report_only != 0) && !prvCrashRamSpanLooksSafe(address, 16u * sizeof(uint32_t)))
    {
        prvWriteString("stack: unavailable or unsafe to read\n");
        return;
    }
    prvPrintMemoryWords(address, 16u);
}

static void prvPrintStackState(void)
{
    u560_tcb_view_t tcb_view;
    uintptr_t tcb_addr = 0u;
    uintptr_t current_sp = (uintptr_t)g_u560_crash_snapshot.current_sp;
    uintptr_t replay_sp = (uintptr_t)g_u560_crash_snapshot.replay_sp;
    uintptr_t replay_fp = (uintptr_t)g_u560_crash_snapshot.replay_fp;
    uintptr_t top_of_stack = 0u;

    if (prvReadCurrentTcbView(&tcb_view, &tcb_addr))
    {
        top_of_stack = (uintptr_t)tcb_view.pxTopOfStack;
    }

    prvWriteString("stack current_sp=");
    prvWriteHex32((uint32_t)current_sp);
    prvWriteString(" replay_sp=");
    prvWriteHex32((uint32_t)replay_sp);
    prvWriteString(" replay_fp=");
    prvWriteHex32((uint32_t)replay_fp);
    prvWriteString(" task_top=");
    prvWriteHex32((uint32_t)top_of_stack);
    prvWriteChar('\n');

    if ((current_sp != 0u) && ((current_sp & 0x3u) == 0u))
    {
        prvWriteString("dump current_sp:\n");
        prvPrintStackWords(current_sp);
    }

    if ((replay_sp != 0u) && (replay_sp != current_sp) && ((replay_sp & 0x3u) == 0u))
    {
        prvWriteString("dump replay_sp:\n");
        prvPrintStackWords(replay_sp);
    }

    if ((top_of_stack != 0u) &&
        (top_of_stack != current_sp) &&
        (top_of_stack != replay_sp) &&
        ((top_of_stack & 0x3u) == 0u))
    {
        prvWriteString("dump task_top:\n");
        prvPrintStackWords(top_of_stack);
    }
}

static void prvPrintRtosState(void)
{
    prvPrintTcbState();
    prvPrintStackState();
}

static void prvMiniDumpPrintHelp(void)
{
    prvWriteString("mini_dump commands:\n");
    prvWriteString("  help                 Show this help\n");
    prvWriteString("  regs                 Show crash snapshot, registers, and fault state\n");
    prvWriteString("  bt                   Show backtrace from captured replay pc/fp\n");
    prvWriteString("  rtos                 Show TCB and stack summary\n");
    prvWriteString("  tasks                Show best-effort task snapshot summary\n");
    prvWriteString("  tcb                  Show current task control block fields\n");
    prvWriteString("  stack                Show crash/task stack pointers and nearby words\n");
    prvWriteString("  md <addr> [words]    Dump 32-bit words from mapped memory\n");
    prvWriteString("  devmem <addr> [val]  Read/write one 32-bit word\n");
#if (ENABLE_U560_CONTROL_PLANE == 1)
    prvWriteString("  ctx                  Show retained deep-sleep context snapshot\n");
    prvWriteString("  dump_mem [off [n]]   Dump retained context raw words\n");
#endif
    prvWriteString("  reboot               Request normal system reboot\n");
    prvWriteString("  reset                Request reboot into download mode\n");
    prvWriteString("  halt                 Leave mini_dump and enter final halt loop\n");
}

static void prvMiniDumpHandleCtx(void)
{
#if (ENABLE_U560_CONTROL_PLANE == 1)
    (void)memset(s_minidump_output, 0, sizeof(s_minidump_output));
    (void)ap_sleep_format_ctx(s_minidump_output, sizeof(s_minidump_output));
    prvWriteString(s_minidump_output);
#else
    prvWriteString("ctx: unavailable (control plane disabled)\n");
#endif
}

static void prvMiniDumpHandleRetentionDump(uint32_t offset_bytes, uint32_t word_count)
{
#if (ENABLE_U560_CONTROL_PLANE == 1)
    (void)memset(s_minidump_output, 0, sizeof(s_minidump_output));
    (void)ap_sleep_format_dump(s_minidump_output,
                                sizeof(s_minidump_output),
                                offset_bytes,
                                prvClampWordCount(word_count));
    prvWriteString(s_minidump_output);
#else
    (void)offset_bytes;
    (void)word_count;
    prvWriteString("dump_mem: unavailable (control plane disabled)\n");
#endif
}

static void prvMiniDumpHandleDevmem(uint32_t argc, char **argv)
{
    uint32_t address;

    if ((argc < 2u) || !prvParseUint32(argv[1], &address))
    {
        prvWriteString("usage: devmem <addr> [value]\n");
        return;
    }

    if (!prvAddressSpanLooksSafe((uintptr_t)address, sizeof(uint32_t)))
    {
        prvWriteString("devmem: address outside known mapped ranges: ");
        prvWriteHex32(address);
        prvWriteChar('\n');
        return;
    }

    if (argc >= 3u)
    {
        uint32_t value;

        if (!prvParseUint32(argv[2], &value))
        {
            prvWriteString("devmem: bad value\n");
            return;
        }

        *(volatile uint32_t *)(uintptr_t)address = value;
        prvWriteHex32(address);
        prvWriteString(": write ");
        prvWriteHex32(value);
        prvWriteString(" OK\n");
    }
    else
    {
        uint32_t value = *(volatile const uint32_t *)(uintptr_t)address;
        prvWriteHex32(address);
        prvWriteString(": ");
        prvWriteHex32(value);
        prvWriteChar('\n');
    }
}

static void prvMiniDumpHandleMemoryDump(uint32_t argc, char **argv)
{
    uint32_t address;
    uint32_t word_count = 16u;

    if ((argc < 2u) || !prvParseUint32(argv[1], &address))
    {
        prvWriteString("usage: md <addr> [words]\n");
        return;
    }

    if ((argc >= 3u) && !prvParseUint32(argv[2], &word_count))
    {
        prvWriteString("md: bad word count\n");
        return;
    }

    prvPrintMemoryWords((uintptr_t)address, word_count);
}

static void prvMiniDumpHandleLine(char *line)
{
    char *argv[U560_MINIDUMP_MAX_ARGS];
    uint32_t argc = prvTokenizeArgs(line, argv, U560_MINIDUMP_MAX_ARGS);

    if (argc == 0u)
    {
        return;
    }

    if ((strcmp(argv[0], "help") == 0) || (strcmp(argv[0], "?") == 0))
    {
        prvMiniDumpPrintHelp();
        return;
    }

    if ((strcmp(argv[0], "regs") == 0) || (strcmp(argv[0], "crash") == 0))
    {
        prvPrintCrashSnapshotState();
        prvPrintSystemRegisters();
        prvPrintFaultRegisters();
        return;
    }

    if ((strcmp(argv[0], "bt") == 0) || (strcmp(argv[0], "backtrace") == 0))
    {
        u560_dump_backtrace("replay",
                            (uintptr_t)g_u560_crash_snapshot.replay_pc,
                            (uintptr_t)g_u560_crash_snapshot.replay_fp);
        return;
    }

    if (strcmp(argv[0], "rtos") == 0)
    {
        prvPrintRtosState();
        return;
    }

    if (strcmp(argv[0], "tasks") == 0)
    {
        prvPrintTaskListState();
        return;
    }

    if (strcmp(argv[0], "tcb") == 0)
    {
        prvPrintTcbState();
        return;
    }

    if (strcmp(argv[0], "stack") == 0)
    {
        prvPrintStackState();
        return;
    }

    if (strcmp(argv[0], "md") == 0)
    {
        prvMiniDumpHandleMemoryDump(argc, argv);
        return;
    }

    if ((strcmp(argv[0], "devmem") == 0) || (strcmp(argv[0], "mw") == 0))
    {
        prvMiniDumpHandleDevmem(argc, argv);
        return;
    }

    if (strcmp(argv[0], "ctx") == 0)
    {
        prvMiniDumpHandleCtx();
        return;
    }

    if (strcmp(argv[0], "dump_mem") == 0)
    {
        uint32_t offset_bytes = 0u;
        uint32_t word_count = 16u;

        if ((argc >= 2u) && !prvParseUint32(argv[1], &offset_bytes))
        {
            prvWriteString("dump_mem: bad offset\n");
            return;
        }
        if ((argc >= 3u) && !prvParseUint32(argv[2], &word_count))
        {
            prvWriteString("dump_mem: bad word count\n");
            return;
        }

        prvMiniDumpHandleRetentionDump(offset_bytes, word_count);
        return;
    }

    if (strcmp(argv[0], "reboot") == 0)
    {
        int ret;

        prvWriteString("reboot: requesting normal system reboot\n");
        ret = sys_monitor_silent_reboot();
        if (ret != 0)
        {
            prvWriteString("reboot: reset request failed ret=");
            prvWriteHex32((uint32_t)ret);
            prvWriteChar('\n');
        }
        return;
    }

    if (strcmp(argv[0], "reset") == 0)
    {
        int ret;

        prvWriteString("reset: requesting reboot into download mode\n");
        ret = sys_monitor_reset_to_download();
        if (ret != 0)
        {
            prvWriteString("reset: reset request failed ret=");
            prvWriteHex32((uint32_t)ret);
            prvWriteChar('\n');
        }
        return;
    }

    if (strcmp(argv[0], "halt") == 0)
    {
        prvWriteString("mini_dump exit -> halt loop\n");
        prvCrashIdleForever();
    }

    prvWriteString("unknown command: ");
    prvWriteString(argv[0]);
    prvWriteString("\n");
}

static void __attribute__((noreturn)) prvMiniDumpLoop(void)
{
    size_t used = 0u;

    (void)memset(s_minidump_line, 0, sizeof(s_minidump_line));
    prvWriteString("mini_dump ready; type 'help'\n");
    prvWriteString("mini> ");

    for (;;)
    {
        char ch;

#if (ENABLE_U560_USB == 1)
        if (u560_crashdump_usb_poll_enabled() != 0)
        {
            u560_usb_crash_poll_once();
        }
#endif
        if (!bsp_uart_getc_nonblock(&ch))
        {
            continue;
        }

        if ((ch == '\r') || (ch == '\n'))
        {
            prvWriteString("\n");
            s_minidump_line[used] = '\0';
            prvMiniDumpHandleLine(s_minidump_line);
            used = 0u;
            s_minidump_line[0] = '\0';
            prvWriteString("mini> ");
            continue;
        }

        if ((ch == '\b') || ((unsigned char)ch == 0x7Fu))
        {
            if (used != 0u)
            {
                used--;
                prvWriteString("\b \b");
            }
            continue;
        }

        if (((unsigned char)ch >= 0x20u) && ((unsigned char)ch <= 0x7Eu))
        {
            if (used < (sizeof(s_minidump_line) - 1u))
            {
                s_minidump_line[used++] = ch;
                prvWriteChar(ch);
            }
        }
    }
}

static int prvFramePointerLooksValid(uintptr_t frame_pointer)
{
    if ((frame_pointer < (U560_APP_DRAM_START + sizeof(uintptr_t))) || (frame_pointer >= U560_APP_DRAM_END))
    {
        return 0;
    }

    if ((frame_pointer & (sizeof(uintptr_t) - 1u)) != 0u)
    {
        return 0;
    }

    return 1;
}

static int prvProgramCounterLooksValid(uintptr_t pc)
{
    return (pc >= U560_APP_DRAM_START) && (pc < U560_APP_DRAM_END);
}

static void prvWriteBacktraceLine(uint32_t depth, uintptr_t pc)
{
    prvWriteString("  #");
    prvWriteDec(depth);
    prvWriteString(" pc=");
    prvWriteHex32((uint32_t)pc);
    if (!prvProgramCounterLooksValid(pc))
    {
        prvWriteString(" ?");
    }
    prvWriteChar('\n');
}

static const char *prvModeName(uint32_t cpsr)
{
    switch (cpsr & 0x1Fu)
    {
    case 0x10u:
        return "usr";
    case 0x11u:
        return "fiq";
    case 0x12u:
        return "irq";
    case 0x13u:
        return "svc";
    case 0x17u:
        return "abt";
    case 0x1Bu:
        return "und";
    case 0x1Fu:
        return "sys";
    default:
        return "unk";
    }
}

static const char *prvSchedulerStateName(BaseType_t state)
{
    switch (state)
    {
    case taskSCHEDULER_RUNNING:
        return "running";
    case taskSCHEDULER_SUSPENDED:
        return "suspended";
    case taskSCHEDULER_NOT_STARTED:
        return "not-started";
    default:
        return "unknown";
    }
}

static const char *prvExceptionName(uint32_t kind)
{
    switch (kind)
    {
    case U560_EXCEPTION_UNDEFINED:
        return "UNDEFINED";
    case U560_EXCEPTION_PREFETCH_ABORT:
        return "PREFETCH_ABORT";
    case U560_EXCEPTION_DATA_ABORT:
        return "DATA_ABORT";
    case U560_EXCEPTION_FIQ:
        return "FIQ";
    default:
        return "UNKNOWN";
    }
}

static void prvPrintCrashHeader(const char *kind)
{
    BaseType_t scheduler_state;

    /* Re-init UART so early-boot crashes still produce logs. */
    bsp_uart_init();

    s_crash_report_active = u560_ap_crash_store_begin();
    scheduler_state = xTaskGetSchedulerState();

    prvWriteString("\n=== U560 FATAL ===\n");
    prvWriteString("kind: ");
    prvWriteString(kind);
    prvWriteChar('\n');
    prvWriteString("mode: ");
    prvWriteString(prvModeName(prvReadCPSR()));
    prvWriteChar('\n');
    prvWriteString("scheduler: ");
    prvWriteString(prvSchedulerStateName(scheduler_state));
    prvWriteChar('\n');
    if (s_crash_report_active != 0)
    {
        u560_ap_crash_store_checkpoint();
    }
}

static void prvPrintCurrentCoreState(uintptr_t caller, uintptr_t frame_pointer)
{
    prvWriteString("caller=");
    prvWriteHex32((uint32_t)caller);
    prvWriteString(" fp=");
    prvWriteHex32((uint32_t)frame_pointer);
    prvWriteChar('\n');
    prvWriteString("sp=");
    prvWriteHex32(prvReadSP());
    prvWriteString(" lr=");
    prvWriteHex32(prvReadLR());
    prvWriteString(" cpsr=");
    prvWriteHex32(prvReadCPSR());
    prvWriteChar('\n');
}

static void prvPrintSystemRegisters(void)
{
    prvWriteString("sctlr=");
    prvWriteHex32(prvReadSCTLR());
    prvWriteString(" actlr=");
    prvWriteHex32(prvReadACTLR());
    prvWriteString(" vbar=");
    prvWriteHex32(prvReadVBAR());
    prvWriteChar('\n');
}

static void prvPrintFaultRegisters(void)
{
    uint32_t dfsr = prvReadDFSR();
    uint32_t dfar = prvReadDFAR();
    uint32_t adfsr = prvReadADFSR();
    uint32_t ifsr = prvReadIFSR();
    uint32_t ifar = prvReadIFAR();
    uint32_t aifsr = prvReadAIFSR();

    /*
     * DFAR/IFAR are only meaningful when a corresponding fault status latch is
     * live. Otherwise they can reflect stale values from firmware or prior
     * faults, which is noisy for assert()/abort() diagnostics.
     */
    if ((dfsr == 0u) && (adfsr == 0u))
    {
        dfar = 0u;
    }
    if ((ifsr == 0u) && (aifsr == 0u))
    {
        ifar = 0u;
    }

    prvWriteString("dfsr=");
    prvWriteHex32(dfsr);
    prvWriteString(" dfar=");
    prvWriteHex32(dfar);
    prvWriteString(" adfsr=");
    prvWriteHex32(adfsr);
    prvWriteChar('\n');
    prvWriteString("ifsr=");
    prvWriteHex32(ifsr);
    prvWriteString(" ifar=");
    prvWriteHex32(ifar);
    prvWriteString(" aifsr=");
    prvWriteHex32(aifsr);
    prvWriteChar('\n');
}

static void prvPrintExceptionFrame(const u560_exception_frame_t *frame)
{
    if (frame == (const u560_exception_frame_t *)0)
    {
        return;
    }

    prvWriteString("pc=");
    prvWriteHex32(frame->pc);
    prvWriteString(" lr=");
    prvWriteHex32(frame->lr);
    prvWriteString(" sp=");
    prvWriteHex32(frame->sp);
    prvWriteString(" spsr=");
    prvWriteHex32(frame->spsr);
    prvWriteChar('\n');

    prvWriteString("r0=");
    prvWriteHex32(frame->r[0]);
    prvWriteString(" r1=");
    prvWriteHex32(frame->r[1]);
    prvWriteString(" r2=");
    prvWriteHex32(frame->r[2]);
    prvWriteString(" r3=");
    prvWriteHex32(frame->r[3]);
    prvWriteChar('\n');

    prvWriteString("r4=");
    prvWriteHex32(frame->r[4]);
    prvWriteString(" r5=");
    prvWriteHex32(frame->r[5]);
    prvWriteString(" r6=");
    prvWriteHex32(frame->r[6]);
    prvWriteString(" r7=");
    prvWriteHex32(frame->r[7]);
    prvWriteChar('\n');

    prvWriteString("r8=");
    prvWriteHex32(frame->r[8]);
    prvWriteString(" r9=");
    prvWriteHex32(frame->r[9]);
    prvWriteString(" r10=");
    prvWriteHex32(frame->r[10]);
    prvWriteString(" r11=");
    prvWriteHex32(frame->r[11]);
    prvWriteChar('\n');

    prvWriteString("r12=");
    prvWriteHex32(frame->r[12]);
    prvWriteChar('\n');
}

static void prvPrintSoftwareFrame(const u560_software_frame_t *frame)
{
    uint32_t i;

    if (frame == (const u560_software_frame_t *)0)
    {
        return;
    }

    prvWriteString("software frame pc=");
    prvWriteHex32(frame->pc);
    prvWriteString(" lr=");
    prvWriteHex32(frame->lr);
    prvWriteString(" sp=");
    prvWriteHex32(frame->sp);
    prvWriteString(" cpsr=");
    prvWriteHex32(frame->cpsr);
    prvWriteChar('\n');
    for (i = 0u; i < 13u; i++)
    {
        prvWriteString("r");
        prvWriteDec(i);
        prvWriteChar('=');
        prvWriteHex32(frame->r[i]);
        if ((i & 3u) == 3u || i == 12u)
        {
            prvWriteChar('\n');
        }
        else
        {
            prvWriteChar(' ');
        }
    }
}

void u560_dump_backtrace(const char *tag, uintptr_t pc, uintptr_t frame_pointer)
{
    uintptr_t current_frame = frame_pointer;
    uint32_t depth = 0u;

    if ((tag != (const char *)0) && (*tag != '\0'))
    {
        prvWriteString(tag);
        prvWriteChar(' ');
    }
    prvWriteString("backtrace:\n");

    if (pc != 0u)
    {
        prvWriteBacktraceLine(depth++, pc);
    }

    if (!prvFramePointerLooksValid(current_frame))
    {
        if (depth == 0u)
        {
            prvWriteString("  <unavailable>\n");
        }
        else
        {
            prvWriteString("  <frame-unavailable>\n");
        }
        return;
    }

    while (depth < U560_BACKTRACE_MAX_DEPTH)
    {
        uintptr_t previous_frame = ((const uintptr_t *)current_frame)[-1];
        uintptr_t return_address = ((const uintptr_t *)current_frame)[0];

        if (return_address == 0u)
        {
            break;
        }

        prvWriteBacktraceLine(depth, return_address);
        depth++;

        if (!prvFramePointerLooksValid(previous_frame) || (previous_frame <= current_frame))
        {
            break;
        }

        current_frame = previous_frame;
    }

    if (depth == 0u)
    {
        prvWriteString("  <unavailable>\n");
    }
}

static void __attribute__((noreturn)) prvHalt(void)
{
    if (s_crash_report_active != 0)
    {
        s_crash_report_only = 1;
        prvPrintCrashSnapshotState();
        u560_ap_crash_store_checkpoint();
        prvWriteString("rtos:\n");
        prvPrintRtosState();
        u560_ap_crash_store_checkpoint();
        s_crash_report_active = 0;
        s_crash_report_only = 0;
    }
    u560_crashdump_prepare_runtime_regions(g_u560_crash_snapshot.current_sp,
                                           g_u560_crash_snapshot.replay_sp,
                                           g_u560_crash_snapshot.replay_fp);
    u560_crashdump_notify_crash(g_u560_crash_snapshot.kind);
    if (sys_monitor_ap_crash_recovery_enabled() != 0)
    {
        prvWriteString("AP crash recovery -> system reboot\n");
        sys_monitor_silent_reboot();
    }
    prvWriteString("system halted -> mini_dump\n");
    prvMiniDumpLoop();
}

void u560_crash_assert_impl(const char *file,
                            unsigned long line,
                            uintptr_t caller,
                            uintptr_t frame_pointer,
                            const u560_software_frame_t *software)
{
    prvCaptureCrashSnapshot(U560_CRASH_SNAPSHOT_ASSERT,
                            caller,
                            frame_pointer,
                            (const u560_exception_frame_t *)0,
                            software);
    prvPrintCrashHeader("ASSERT");
    prvWriteString("file: ");
    prvWriteString(file);
    prvWriteString(":");
    prvWriteDec((uint32_t)line);
    prvWriteChar('\n');
    prvPrintCurrentCoreState(caller, frame_pointer);
    u560_dump_backtrace("assert", caller, frame_pointer);
    prvPrintSystemRegisters();
    prvPrintFaultRegisters();
    prvHalt();

    prvCrashIdleForever();
}

void u560_crash_abort_reason_impl(const char *reason,
                                  uintptr_t caller,
                                  uintptr_t frame_pointer,
                                  const u560_software_frame_t *software)
{
    prvCaptureCrashSnapshot(U560_CRASH_SNAPSHOT_ABORT,
                            caller,
                            frame_pointer,
                            (const u560_exception_frame_t *)0,
                            software);
    prvPrintCrashHeader("ABORT");
    prvWriteString("reason: ");
    prvWriteString(reason);
    prvWriteChar('\n');
    prvPrintCurrentCoreState(caller, frame_pointer);
    u560_dump_backtrace("abort", caller, frame_pointer);
    prvPrintSystemRegisters();
    prvPrintFaultRegisters();
    prvHalt();
}

void u560_exception_entry(const u560_exception_frame_t *frame)
{
    prvCaptureCrashSnapshot(U560_CRASH_SNAPSHOT_EXCEPTION,
                            frame != (const u560_exception_frame_t *)0 ? (uintptr_t)frame->pc : 0u,
                            frame != (const u560_exception_frame_t *)0 ? (uintptr_t)frame->r[11] : 0u,
                            frame,
                            (const u560_software_frame_t *)0);
    prvPrintCrashHeader(prvExceptionName(frame != (const u560_exception_frame_t *)0 ? frame->kind : 0u));
    prvPrintExceptionFrame(frame);
    if (frame != (const u560_exception_frame_t *)0)
    {
        u560_dump_backtrace("exception", (uintptr_t)frame->pc, (uintptr_t)frame->r[11]);
    }
    prvPrintSystemRegisters();
    prvPrintFaultRegisters();
    prvHalt();
}

void u560_abort_impl(const u560_software_frame_t *software)
{
    u560_crash_abort_reason_impl("abort()",
                                 software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                                 software != (const u560_software_frame_t *)0 ? software->r[11] : 0u,
                                 software);
}

void u560_c_assert_impl(const char *file,
                        int line,
                        const char *func,
                        const char *expr,
                        const u560_software_frame_t *software)
{
    prvCaptureCrashSnapshot(U560_CRASH_SNAPSHOT_C_ASSERT,
                            software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                            software != (const u560_software_frame_t *)0 ? software->r[11] : 0u,
                            (const u560_exception_frame_t *)0,
                            software);
    prvPrintCrashHeader("C_ASSERT");
    prvWriteString("file: ");
    prvWriteString(file);
    prvWriteString(":");
    prvWriteDec((uint32_t)line);
    prvWriteChar('\n');
    if (func != (const char *)0)
    {
        prvWriteString("func: ");
        prvWriteString(func);
        prvWriteChar('\n');
    }
    if (expr != (const char *)0)
    {
        prvWriteString("expr: ");
        prvWriteString(expr);
        prvWriteChar('\n');
    }
    prvPrintCurrentCoreState(software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                             software != (const u560_software_frame_t *)0 ? software->r[11] : 0u);
    u560_dump_backtrace("c-assert",
                        software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                        software != (const u560_software_frame_t *)0 ? software->r[11] : 0u);
    prvPrintSystemRegisters();
    prvPrintFaultRegisters();
    prvHalt();
}

void u560_aeabi_assert_impl(const char *expr,
                            const char *file,
                            int line,
                            const u560_software_frame_t *software)
{
    prvCaptureCrashSnapshot(U560_CRASH_SNAPSHOT_AEABI_ASSERT,
                            software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                            software != (const u560_software_frame_t *)0 ? software->r[11] : 0u,
                            (const u560_exception_frame_t *)0,
                            software);
    prvPrintCrashHeader("AEABI_ASSERT");
    if (file != (const char *)0)
    {
        prvWriteString("file: ");
        prvWriteString(file);
        prvWriteString(":");
        prvWriteDec((uint32_t)line);
        prvWriteChar('\n');
    }
    if (expr != (const char *)0)
    {
        prvWriteString("expr: ");
        prvWriteString(expr);
        prvWriteChar('\n');
    }
    prvPrintCurrentCoreState(software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                             software != (const u560_software_frame_t *)0 ? software->r[11] : 0u);
    u560_dump_backtrace("aeabi-assert",
                        software != (const u560_software_frame_t *)0 ? software->pc : 0u,
                        software != (const u560_software_frame_t *)0 ? software->r[11] : 0u);
    prvPrintSystemRegisters();
    prvPrintFaultRegisters();
    prvHalt();
}
