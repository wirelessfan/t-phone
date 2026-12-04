/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dev_common.h
Description : Common device driver types and status codes.
History:
***************************************************************************/

/* dev_common.h - Common device HAL framework definitions */
#ifndef _DEVICE_HAL_COMMON_H_
#define _DEVICE_HAL_COMMON_H_

#include <stdint.h>
#include <stddef.h>
#include "basic_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Error codes ---- */
/* E_OK = 0, defined in basic_state.h */
#define E_OPNED     (1)     /* device already opened */
#define E_SYS       (-5)    /* system / hardware error */
#define E_PAR       (-6)    /* invalid parameter */
#define E_OBJ       (-7)    /* invalid object */
#define E_CLSED     (-8)    /* device not opened */
#define E_CTX       (-9)    /* context error (e.g. transfer in progress) */
#define E_NOSPT     (-10)   /* operation not supported */

/* ---- Device mode ---- */
#define DEV_MASTER_MODE     (0U)
#define DEV_SLAVE_MODE      (1U)

/* ---- Device status bits ---- */
#define DEV_ENABLED         (0x00000001U)   /*!< Device is enabled/open */
#define DEV_IN_TX_INT       (0x00000002U)   /*!< Currently in TX (interrupt) */
#define DEV_IN_RX_INT       (0x00000004U)   /*!< Currently in RX (interrupt) */
#define DEV_IN_XFER         (0x00000008U)   /*!< Currently in transfer */
#define DEV_IN_TX_ABRT      (0x00000010U)   /*!< TX abort pending */
#define DEV_IN_XFER_ABRT    (0x00000020U)   /*!< Transfer abort pending */
/* Aliases used by dw_spi.h DW_SPI_IN_TX/RX/XFER macros */
#define DEV_IN_TX           DEV_IN_TX_INT
#define DEV_IN_RX           DEV_IN_RX_INT
#define DEV_IN_RX_ABRT      DEV_IN_XFER_ABRT

/* ---- Interrupt number sentinel ---- */
#define DEV_INTNO_INVALID   (0xFFFFFFFFU)

/* ---- Generic buffer structure ---- */
typedef struct {
    void    *buf;   /*!< Pointer to buffer data */
    uint32_t len;   /*!< Length of the buffer in bytes */
} DEV_BUFFER, *DEV_BUFFER_PTR;

/* ---- Alignment check macros ---- */
/** Check that pointer p is aligned to n bytes */
#define CHECK_ALIGN_BYTES(p, n)     (((uintptr_t)(p) & ((n) - 1U)) == 0U)
/** Check that pointer p is 4-byte aligned */
#define CHECK_ALIGN_4BYTES(p)       CHECK_ALIGN_BYTES((p), 4U)

/* ---- Error-handling helper ---- */
/**
 * @brief Evaluate EXPR; if false set ercd = ERROR_CODE and jump to label.
 * Conventional usage:  CHECK_EXP(condition, ercd, E_PAR, error_exit)
 */
#define CHECK_EXP(EXPR, ercd_var, ERROR_CODE, label)  \
    do {                                               \
        if (!(EXPR)) {                                 \
            (ercd_var) = (ERROR_CODE);                 \
            goto label;                                \
        }                                              \
    } while (0)

/* ---- Utility macros ---- */
/** Cast an integer value to void* without a warning */
#define CONV2VOID(x)        ((void *)(uintptr_t)(x))

/** Build a system control command value */
#define DEV_SET_SYSCMD(cmd) ((uint32_t)(cmd))

/** Build a user-defined control command value */
#define DEV_SET_USRCMD(cmd) ((uint32_t)(0x80000000U | (cmd)))

/* ---- Callback type ---- */
typedef void (*DEV_CALLBACK)(void *param);

#ifdef __cplusplus
}
#endif

#endif /* _DEVICE_HAL_COMMON_H_ */
