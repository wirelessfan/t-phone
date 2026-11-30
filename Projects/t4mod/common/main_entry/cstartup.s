/*
 * U560 P1 ARMv7-A (Cortex-A7) startup.
 * - Installs a small vector table that points to FreeRTOS SWI/IRQ handlers.
 * - Sets up mode stacks.
 * - Initializes .data/.bss.
 */

    .arm
    /* We execute a couple of VFP/NEON system instructions early. */
    .fpu neon

/* Recovery's assembler flags select HyperRAM without an AP base override. */
#if !defined(U560_AP_DRAM_BASE) && (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
#define U560_AP_DRAM_BASE U560_AP_T4_DRAM_BASE
#endif
#include "u560_addr.h"

/* Share retained/wakeup addresses with C for T4, recovery and legacy P1. */
#define AP_RET_CTX_ADDR      U560_CA7_RET_CTX_ADDR
#define AP_WAKE_STACK_TOP    U560_CA7_WAKE_STACK_TOP
#define USR_MODE              0x10
#define FIQ_MODE              0x11
#define IRQ_MODE              0x12
#define SVC_MODE              0x13
#define ABT_MODE              0x17
#define UND_MODE              0x1B
#define SYS_MODE              0x1F

#define I_Bit                0x80
#define F_Bit                0x40

#define IRQ_MODE_MASKED      0xD2
#define SVC_MODE_MASKED      0xD3
#define FIQ_MODE_MASKED      0xD1
#define ABT_MODE_MASKED      0xD7
#define UND_MODE_MASKED      0xDB
#define SYS_MODE_MASKED      0xDF

#define AP_RET_MAGIC         0x43574137
#define AP_RET_VERSION       0x00060000
#define AP_SLEEP_STATUS_PREPARED 0x53504C50
#define AP_SLEEP_STATUS_SLEEPING 0x534C4550
#define AP_RET_DEBUG_BASE    (AP_RET_CTX_ADDR + 0x200)
#define AP_RET_STAGE_MARKER_ADDR   (AP_RET_DEBUG_BASE + 0x00)
#define AP_RET_STEPIND_ADDR        (AP_RET_DEBUG_BASE + 0x04)
#define AP_STAGE_RESET_HANDLER         0xA7010001
#define AP_STAGE_WARM_DETECTED         0xA7010002
#define AP_STAGE_WAKE_REINIT_CALL      0xA7010003
#define AP_STAGE_WAKE_REINIT_RETURN    0xA7010004
#define AP_STAGE_WAKE_ENTRY            0xA7010005
#define AP_STAGE_WAKE_MODE_RESTORE     0xA7010006
#define AP_STAGE_WAKE_GPR_RESTORE      0xA7010007
#define AP_STAGE_WAKE_RETURN_TO_CALLER 0xA7010008
#define AP_STAGE_SLEEP_WFI             0xA7030003
#define AP_STEPIND_ASM_WARM_DETECTED    0xCA701201
#define AP_STEPIND_ASM_WAKE_REINIT_CALL 0xCA701202
#define AP_STEPIND_ASM_WAKE_REINIT_RET  0xCA701203
#define AP_STEPIND_ASM_WAKE_ENTRY       0xCA701204
#define AP_STEPIND_ASM_WAKE_GPR_RESTORE 0xCA701205
#define AP_STEPIND_ASM_WAKE_RETURN      0xCA701206
#define AP_STEPIND_ASM_DEEP_ENTER       0xCA701301
#define AP_STEPIND_ASM_DEEP_SAVED       0xCA701302
#define AP_STEPIND_ASM_DEEP_PREPARE     0xCA701303
#define AP_STEPIND_ASM_DEEP_WFI         0xCA701304

#define AP_CTX_OFF_MAGIC            0
#define AP_CTX_OFF_VERSION          4
#define AP_CTX_OFF_SAVED_CPSR       16
#define AP_CTX_OFF_SAVED_R0         28
#define AP_CTX_OFF_SAVED_R13_SYS    80
#define AP_CTX_OFF_SAVED_R14_SYS    84
#define AP_CTX_OFF_SAVED_R13_IRQ    88
#define AP_CTX_OFF_SAVED_R14_IRQ    92
#define AP_CTX_OFF_SAVED_SPSR_IRQ   96
#define AP_CTX_OFF_SAVED_R13_SVC    100
#define AP_CTX_OFF_SAVED_R14_SVC    104
#define AP_CTX_OFF_SAVED_SPSR_SVC   108
#define AP_CTX_OFF_RESUME_COUNT     112
#define AP_CTX_OFF_LAST_STATUS      116

#define TMP_R0         0
#define TMP_R8         32
#define TMP_LR         52
#define TMP_CPSR       56
#define TMP_SP         60
#define TMP_FRAME_SIZE 64

    .globl reset
    .extern u560_exception_entry
#ifndef U560_RECOVERY_FULL_HYPERRAM
    .extern ap_wakeup_reinit
#endif
    .extern ap_deep_sleep_prepare

    .macro AP_WRITE_STAGE reg_addr, reg_val, stage
    ldr \reg_addr, =AP_RET_STAGE_MARKER_ADDR
    ldr \reg_val, =\stage
    str \reg_val, [\reg_addr]
    .endm

    .macro AP_WRITE_STEPIND reg_addr, reg_val, step
    ldr \reg_addr, =AP_RET_STEPIND_ADDR
    ldr \reg_val, =\step
    str \reg_val, [\reg_addr]
    .endm

    .section .text.reset
    .align 4
    .type reset, %function
reset:
_exception_vectors:
    b _start
    b Undefined_Handler
    b SWI_Handler
    b Prefetch_Handler
    b Abort_Handler
    .word 0
    b IRQ_Handler
    b FIQ_Handler

_start:
    /* Mask interrupts while bringing up. */
    cpsid if
    AP_WRITE_STAGE r2, r3, AP_STAGE_RESET_HANDLER
    /* Reset SCTLR settings: disable caches, MMU, branch prediction and high vectors. */
    mrc p15, 0, r0, c1, c0, 0
    bic r0, r0, #(0x1 << 12)    /* I-cache */
    bic r0, r0, #(0x1 << 2)     /* D-cache */
    bic r0, r0, #0x1            /* MMU */
    bic r0, r0, #(0x1 << 11)    /* Branch prediction */
    bic r0, r0, #(0x1 << 13)    /* High vectors */
    mcr p15, 0, r0, c1, c0, 0
    isb

    /*
     * Enable VFP/NEON early (U-Boot-style) so any later stage that might
     * accidentally touch VFP state will not UNDEF.
     *
     * CPACR: enable CP10/CP11 full access and clear ASEDIS/D32DIS in case
     * firmware left VFP/NEON restricted.
     * FPEXC: set EN bit.
     */
    mrc p15, 0, r1, c1, c0, 2
    bic r1, r1, #(0x1 << 31)    /* CPACR.ASEDIS */
    bic r1, r1, #(0x1 << 30)    /* CPACR.D32DIS */
    orr r1, r1, #(0x3 << 20)    /* CPACR.cp10: full access */
    orr r1, r1, #(0x3 << 22)    /* CPACR.cp11: full access */
    mcr p15, 0, r1, c1, c0, 2
    isb

    fmrx r1, FPEXC
    orr r1, r1, #(0x1 << 30)    /* FPEXC.EN */
    fmxr FPEXC, r1
    isb

    /*
     * Enable ACTLR.SMP (bit[6]) as early as possible.
     * U560 Cortex-A7 cache hierarchy expects SMP=1 for coherent cache behavior.
     */
    mrc p15, 0, r0, c1, c0, 1
    orr r0, r0, #(0x1 << 6)
    mcr p15, 0, r0, c1, c0, 1
    dsb
    isb

    /* Set VBAR to our vector table. */
    ldr r0, =_exception_vectors
    mcr p15, 0, r0, c12, c0, 0
    isb

    /* Set up stacks for privileged modes. */
    ldr r0, =_stack_top

#define SVC_STACK_SIZE 0x2000
#define IRQ_STACK_SIZE 0x1000
#ifdef U560_RECOVERY_FULL_HYPERRAM
#define FIQ_STACK_SIZE 0x400
#define ABT_STACK_SIZE 0x200
#define UND_STACK_SIZE 0x200
#else
/* Fatal diagnostics and polled USB run on the exception mode stack.
 * The boot stack reservation is 64 KiB; all mode stacks use 24 KiB. */
#define FIQ_STACK_SIZE 0x1000
#define ABT_STACK_SIZE 0x1000
#define UND_STACK_SIZE 0x1000
#endif

    cps #SVC_MODE
    mov sp, r0
    sub r0, r0, #SVC_STACK_SIZE

    cps #IRQ_MODE
    mov sp, r0
    sub r0, r0, #IRQ_STACK_SIZE

    cps #FIQ_MODE
    mov sp, r0
    sub r0, r0, #FIQ_STACK_SIZE

    cps #ABT_MODE
    mov sp, r0
    sub r0, r0, #ABT_STACK_SIZE

    cps #UND_MODE
    mov sp, r0
    sub r0, r0, #UND_STACK_SIZE

    cps #SYS_MODE
    mov sp, r0

#ifndef U560_RECOVERY_FULL_HYPERRAM
    ldr r0, =AP_RET_CTX_ADDR
    ldr r1, [r0, #AP_CTX_OFF_MAGIC]
    ldr r2, =AP_RET_MAGIC
    cmp r1, r2
    bne 1f
    ldr r1, [r0, #AP_CTX_OFF_VERSION]
    ldr r2, =AP_RET_VERSION
    cmp r1, r2
    bne 1f
    ldr r1, [r0, #AP_CTX_OFF_LAST_STATUS]
    ldr r2, =AP_SLEEP_STATUS_SLEEPING
    cmp r1, r2
    bne 1f

    AP_WRITE_STAGE r1, r2, AP_STAGE_WARM_DETECTED
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_WARM_DETECTED
    msr CPSR_c, #SVC_MODE_MASKED
    ldr sp, =AP_WAKE_STACK_TOP
    ldr r1, =AP_SLEEP_STATUS_PREPARED
    str r1, [r0, #AP_CTX_OFF_LAST_STATUS]

    ldr r1, =_exception_vectors
    mcr p15, 0, r1, c12, c0, 0
    isb

    AP_WRITE_STAGE r1, r2, AP_STAGE_WAKE_REINIT_CALL
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_WAKE_REINIT_CALL
    bl ap_wakeup_reinit
    AP_WRITE_STAGE r1, r2, AP_STAGE_WAKE_REINIT_RETURN
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_WAKE_REINIT_RET
    b ca7WakeupEntry
#endif

    /* Copy .data (safe even if LMA==VMA). */
1:
    ldr r1, =_sidata
    ldr r2, =_sdata
    ldr r3, =_edata
1:
    cmp r2, r3
    bcs 2f
    ldr r0, [r1], #4
    str r0, [r2], #4
    b 1b

2:
    /* Zero .bss */
    ldr r2, =_sbss
    ldr r3, =_ebss
    mov r0, #0
3:
    cmp r2, r3
    bcs 4f
    str r0, [r2], #4
    b 3b

4:
    /* Clear the uncached log section when allocated. */
    ldr r2, =__rtt_uncached_start__
    ldr r3, =__rtt_uncached_end__
5:
    cmp r2, r3
    bcs 6f
    str r0, [r2], #4
    b 5b

6:
    /* Zero dedicated USB uncached fixed DRAM window. */
    ldr r2, =__usb_uncached_start__
    ldr r3, =__usb_uncached_end__
7:
    cmp r2, r3
    bcs 8f
    str r0, [r2], #4
    b 7b

8:
    bl SystemInit

    /* Enable interrupts for application. The port will manage masks. */
    cpsie if

    bl main

    b .

    .section .text.handler
    .align 4

#define U560_EXC_FRAME_SIZE   72
#define U560_EXC_SP_OFFSET    52
#define U560_EXC_LR_OFFSET    56
#define U560_EXC_PC_OFFSET    60
#define U560_EXC_SPSR_OFFSET  64
#define U560_EXC_KIND_OFFSET  68

    .macro save_exception_and_panic kind, pc_adjust
    cpsid if
    sub sp, sp, #U560_EXC_FRAME_SIZE
    stmia sp, {r0-r12}
    mrs r0, spsr
    str r0, [sp, #U560_EXC_SPSR_OFFSET]
    /* For UNDEF, LR adjustment depends on the original ISA state (ARM vs Thumb). */
    .if \kind == 1
        tst r0, #0x20              /* SPSR.T */
        subne r1, lr, #2           /* Thumb: LR = fault_pc + 2 */
        subeq r1, lr, #\pc_adjust  /* ARM:   LR = fault_pc + 4 */
        str r1, [sp, #U560_EXC_PC_OFFSET]
    .else
        sub r1, lr, #\pc_adjust
        str r1, [sp, #U560_EXC_PC_OFFSET]
    .endif
    mov r0, #\kind
    str r0, [sp, #U560_EXC_KIND_OFFSET]
    mov r0, sp
    bl capture_fault_banked_regs
    b u560_exception_entry
    .endm

Undefined_Handler:
    save_exception_and_panic 1, 4
Prefetch_Handler:
    save_exception_and_panic 2, 4
Abort_Handler:
    save_exception_and_panic 3, 8
FIQ_Handler:
    save_exception_and_panic 4, 4

    /* r0 points into the exception stack. Only r0-r3 are scratch, because
     * they are shared even when the fault interrupted FIQ's r8-r14 bank.
     * Keep the handler's ARM state and interrupt masks while reading the
     * original bank; never use or write the possibly damaged fault stack. */
    .type capture_fault_banked_regs, %function
capture_fault_banked_regs:
    mrs r2, cpsr
    ldr r1, [r0, #U560_EXC_SPSR_OFFSET]
    and r1, r1, #0x1f
    cmp r1, #USR_MODE
    moveq r1, #SYS_MODE          /* Same SP/LR bank, retain privilege. */
    and r3, r2, #0x1f
    cmp r1, r3
    beq 1f
    /* MON/HYP cannot be entered this way from a normal PL1 handler. */
    cmp r1, #0x16
    cmpne r1, #0x1a
    beq 2f
    bic r3, r2, #0x1f
    orr r3, r3, r1
    msr cpsr_c, r3
    add r1, r0, #32
    stmia r1, {r8-r12}
    mov r1, sp
    mov r3, lr
    msr cpsr_c, r2
    b 3f
1:
    /* A same-mode nested exception already overwrote its original LR. */
    add r1, r0, #U560_EXC_FRAME_SIZE
    b 4f
2:
    mov r1, #0
4:
    mov r3, #0                 /* Unknown, not an exception return PC. */
3:
    str r1, [r0, #U560_EXC_SP_OFFSET]
    str r3, [r0, #U560_EXC_LR_OFFSET]
    bx lr
    .size capture_fault_banked_regs, .-capture_fault_banked_regs

/*
 * Software abort/assert entry frames.  Save the caller's registers before
 * C argument handling and function prologue can overwrite them.  The frame
 * layout matches u560_software_frame_t: r0-r12, sp, lr, cpsr, pc.
 *
 * Recovery provides its own lightweight exception/assert handling and does
 * not link bw_diag/crash_diag.c.  Keep these entry points out of that image
 * so the linker does not require the AP crash-diag implementation symbols.
 */
#ifndef U560_RECOVERY_FULL_HYPERRAM
#define U560_SW_FRAME_SIZE   72
#define U560_SW_SP_OFFSET    52
#define U560_SW_LR_OFFSET    56
#define U560_SW_CPSR_OFFSET  60
#define U560_SW_PC_OFFSET    64

    .macro save_software_frame
    sub sp, sp, #U560_SW_FRAME_SIZE
    stmia sp, {r0-r12}
    add r12, sp, #U560_SW_FRAME_SIZE
    str r12, [sp, #U560_SW_SP_OFFSET]
    str lr, [sp, #U560_SW_LR_OFFSET]
    mrs r12, cpsr
    str r12, [sp, #U560_SW_CPSR_OFFSET]
    bic r12, lr, #1
    sub r12, r12, #4
    str r12, [sp, #U560_SW_PC_OFFSET]
    .endm

    .global u560_crash_assert
    .type u560_crash_assert, %function
u560_crash_assert:
    save_software_frame
    mov r4, sp
    sub sp, sp, #8
    str r4, [sp]
    ldmia r4, {r0-r3}
    bl u560_crash_assert_impl

    .global u560_crash_abort_reason
    .type u560_crash_abort_reason, %function
u560_crash_abort_reason:
    save_software_frame
    mov r4, sp
    sub sp, sp, #8
    str r4, [sp]
    ldmia r4, {r0-r2}
    mov r3, r4
    bl u560_crash_abort_reason_impl

    .global abort
    .type abort, %function
abort:
    save_software_frame
    mov r0, sp
    bl u560_abort_impl

    .global __assert_func
    .type __assert_func, %function
__assert_func:
    save_software_frame
    mov r4, sp
    sub sp, sp, #8
    str r4, [sp]
    ldmia r4, {r0-r3}
    bl u560_c_assert_impl

    .global __aeabi_assert
    .type __aeabi_assert, %function
__aeabi_assert:
    save_software_frame
    mov r4, sp
    sub sp, sp, #8
    str r4, [sp]
    ldmia r4, {r0-r2}
    mov r3, r4
    bl u560_aeabi_assert_impl
#endif

    .section .text.handler
    .align 4
SWI_Handler:
    b FreeRTOS_SWI_Handler

    .section .text.handler
    .align 4
IRQ_Handler:
    b FreeRTOS_IRQ_Handler

    .section .text.wakeup, "ax"
    .align 4
    .arm
    .global ca7WakeupEntry
    .type ca7WakeupEntry, %function
ca7WakeupEntry:
    AP_WRITE_STAGE r0, r1, AP_STAGE_WAKE_ENTRY
    AP_WRITE_STEPIND r0, r1, AP_STEPIND_ASM_WAKE_ENTRY
    ldr r4, =AP_RET_CTX_ADDR

    AP_WRITE_STAGE r0, r1, AP_STAGE_WAKE_MODE_RESTORE
    ldr r5, [r4, #AP_CTX_OFF_SAVED_CPSR]

    msr CPSR_c, #IRQ_MODE_MASKED
    ldr sp, [r4, #AP_CTX_OFF_SAVED_R13_IRQ]
    ldr lr, [r4, #AP_CTX_OFF_SAVED_R14_IRQ]
    ldr r0, [r4, #AP_CTX_OFF_SAVED_SPSR_IRQ]
    msr SPSR_cxsf, r0

    msr CPSR_c, #SVC_MODE_MASKED
    ldr sp, [r4, #AP_CTX_OFF_SAVED_R13_SVC]
    ldr lr, [r4, #AP_CTX_OFF_SAVED_R14_SVC]
    ldr r0, [r4, #AP_CTX_OFF_SAVED_SPSR_SVC]
    msr SPSR_cxsf, r0

    mov r0, r5
    bic r0, r0, #0x1F
    orr r0, r0, #SYS_MODE
    msr CPSR_cxsf, r0
    ldr sp, [r4, #AP_CTX_OFF_SAVED_R13_SYS]
    ldr lr, [r4, #AP_CTX_OFF_SAVED_R14_SYS]

    AP_WRITE_STAGE r0, r1, AP_STAGE_WAKE_GPR_RESTORE
    AP_WRITE_STEPIND r0, r1, AP_STEPIND_ASM_WAKE_GPR_RESTORE
    add r0, r4, #AP_CTX_OFF_SAVED_R0
    ldmia r0, {r0-r12}
    AP_WRITE_STAGE r1, r2, AP_STAGE_WAKE_RETURN_TO_CALLER
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_WAKE_RETURN
    bx lr

    .section .text.sleep, "ax"
    .align 4
    .arm
    .global ap_deep_sleep
    .type ap_deep_sleep, %function
ap_deep_sleep:
    AP_WRITE_STEPIND r0, r1, AP_STEPIND_ASM_DEEP_ENTER
    sub sp, sp, #TMP_FRAME_SIZE
    stmia sp, {r0-r12, lr}
    mrs r0, CPSR
    str r0, [sp, #TMP_CPSR]
    add r1, sp, #TMP_FRAME_SIZE
    str r1, [sp, #TMP_SP]

    mov r5, sp
    ldr r4, =AP_RET_CTX_ADDR
    ldr r0, =AP_RET_MAGIC
    str r0, [r4, #AP_CTX_OFF_MAGIC]
    ldr r0, =AP_RET_VERSION
    str r0, [r4, #AP_CTX_OFF_VERSION]

    ldr r0, [r5, #TMP_CPSR]
    str r0, [r4, #AP_CTX_OFF_SAVED_CPSR]

    add r0, r5, #TMP_R0
    add r1, r4, #AP_CTX_OFF_SAVED_R0
    ldmia r0!, {r2-r3, r6-r11}
    stmia r1!, {r2-r3, r6-r11}
    ldmia r0!, {r2-r3, r6-r8}
    stmia r1!, {r2-r3, r6-r8}

    ldr r0, [r5, #TMP_SP]
    str r0, [r4, #AP_CTX_OFF_SAVED_R13_SYS]
    ldr r0, [r5, #TMP_LR]
    str r0, [r4, #AP_CTX_OFF_SAVED_R14_SYS]
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_DEEP_SAVED

    /* Keep the final WFI handoff at CPU-IRQ scope only.  The GIC state stays
     * untouched while CM3 takes over the warm-reboot path. */
    cpsid i

    msr CPSR_c, #IRQ_MODE_MASKED
    str sp, [r4, #AP_CTX_OFF_SAVED_R13_IRQ]
    str lr, [r4, #AP_CTX_OFF_SAVED_R14_IRQ]
    mrs r0, SPSR
    str r0, [r4, #AP_CTX_OFF_SAVED_SPSR_IRQ]

    msr CPSR_c, #SVC_MODE_MASKED
    str sp, [r4, #AP_CTX_OFF_SAVED_R13_SVC]
    str lr, [r4, #AP_CTX_OFF_SAVED_R14_SVC]
    mrs r0, SPSR
    str r0, [r4, #AP_CTX_OFF_SAVED_SPSR_SVC]

    msr CPSR_c, #SVC_MODE_MASKED
    ldr r0, [r4, #AP_CTX_OFF_RESUME_COUNT]
    add r0, r0, #1
    str r0, [r4, #AP_CTX_OFF_RESUME_COUNT]

    mov r0, r4
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_DEEP_PREPARE
    bl ap_deep_sleep_prepare
    AP_WRITE_STAGE r1, r2, AP_STAGE_SLEEP_WFI
    AP_WRITE_STEPIND r1, r2, AP_STEPIND_ASM_DEEP_WFI
9:
    dsb sy
    wfi
    b 9b

    /* Weak fallbacks; overridden by the FreeRTOS port if linked in. */
    .weak FreeRTOS_SWI_Handler
FreeRTOS_SWI_Handler:
    b FreeRTOS_SWI_Handler

    .weak FreeRTOS_IRQ_Handler
FreeRTOS_IRQ_Handler:
    b FreeRTOS_IRQ_Handler
