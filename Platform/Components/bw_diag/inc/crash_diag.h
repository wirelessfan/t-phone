/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : crash_diag.h
Description : AP assertion and exception diagnostics.
History:
***************************************************************************/

#ifndef U560_CRASH_DIAG_H
#define U560_CRASH_DIAG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
    U560_EXCEPTION_UNDEFINED = 1,
    U560_EXCEPTION_PREFETCH_ABORT = 2,
    U560_EXCEPTION_DATA_ABORT = 3,
    U560_EXCEPTION_FIQ = 4
};

typedef struct
{
    uint32_t r[13];
    uint32_t sp;   /* Fault-mode SP; zero if that bank cannot be read. */
    uint32_t lr;   /* Fault-mode LR; zero if overwritten by a nested exception. */
    uint32_t pc;
    uint32_t spsr;
    uint32_t kind;
} u560_exception_frame_t;

/* Register state captured before entering the C abort/assert handler. */
typedef struct
{
    uint32_t r[13];
    uint32_t sp;
    uint32_t lr;
    uint32_t cpsr;
    uint32_t pc;
} u560_software_frame_t;

enum
{
    U560_CRASH_SNAPSHOT_NONE = 0,
    U560_CRASH_SNAPSHOT_ASSERT = 1,
    U560_CRASH_SNAPSHOT_ABORT = 2,
    U560_CRASH_SNAPSHOT_C_ASSERT = 3,
    U560_CRASH_SNAPSHOT_AEABI_ASSERT = 4,
    U560_CRASH_SNAPSHOT_EXCEPTION = 5
};

#define U560_CRASH_SNAPSHOT_MAGIC   (0x43525348u)
#define U560_CRASH_SNAPSHOT_VERSION (2u)

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t kind;
    uint32_t flags;
    uint32_t current_pc;
    uint32_t current_fp;
    uint32_t current_sp;
    uint32_t current_lr;
    uint32_t current_cpsr;
    uint32_t replay_pc;
    uint32_t replay_fp;
    uint32_t replay_sp;
    uint32_t replay_lr;
    uint32_t replay_cpsr;
    uint32_t previous_frame;
    uint32_t next_return_address;
    u560_exception_frame_t exception_frame;
    u560_software_frame_t software_frame;
    uint32_t fault_dfsr;
    uint32_t fault_dfar;
    uint32_t fault_adfsr;
    uint32_t fault_ifsr;
    uint32_t fault_ifar;
    uint32_t fault_aifsr;
    uint32_t fault_mode;
    uint32_t fault_address;
} u560_crash_snapshot_t;

_Static_assert(sizeof(u560_crash_snapshot_t) == (59u * sizeof(uint32_t)),
               "crash snapshot layout must remain 59 words");

static inline __attribute__((always_inline)) uintptr_t u560_get_caller_frame_pointer(void)
{
    uintptr_t frame_pointer = (uintptr_t)__builtin_frame_address(0);

    if ((frame_pointer < sizeof(uintptr_t)) || ((frame_pointer & (sizeof(uintptr_t) - 1u)) != 0u))
    {
        return 0u;
    }

    return ((const uintptr_t *)frame_pointer)[-1];
}

extern volatile u560_crash_snapshot_t g_u560_crash_snapshot;

void u560_crash_assert(const char *file,
                       unsigned long line,
                       uintptr_t caller,
                       uintptr_t frame_pointer) __attribute__((noreturn));
void u560_crash_abort_reason(const char *reason,
                             uintptr_t caller,
                             uintptr_t frame_pointer) __attribute__((noreturn));
void u560_crash_assert_impl(const char *file,
                            unsigned long line,
                            uintptr_t caller,
                            uintptr_t frame_pointer,
                            const u560_software_frame_t *software) __attribute__((noreturn));
void u560_crash_abort_reason_impl(const char *reason,
                                  uintptr_t caller,
                                  uintptr_t frame_pointer,
                                  const u560_software_frame_t *software) __attribute__((noreturn));
void u560_abort_impl(const u560_software_frame_t *software) __attribute__((noreturn));
void u560_c_assert_impl(const char *file,
                        int line,
                        const char *func,
                        const char *expr,
                        const u560_software_frame_t *software) __attribute__((noreturn));
void u560_aeabi_assert_impl(const char *expr,
                            const char *file,
                            int line,
                            const u560_software_frame_t *software) __attribute__((noreturn));
void u560_exception_entry(const u560_exception_frame_t *frame) __attribute__((noreturn));
void u560_dump_backtrace(const char *tag,
                         uintptr_t pc,
                         uintptr_t frame_pointer);

#ifdef __cplusplus
}
#endif

#endif /* U560_CRASH_DIAG_H */
