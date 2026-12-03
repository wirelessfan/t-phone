/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : basic_state.h
Description : Common driver states and return codes.
History:
***************************************************************************/

#ifndef BASIC_STATE_H
#define BASIC_STATE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    GLO_DISABLE = 0U,
    GLO_ENABLE = 1U
} FunctionalState;

typedef enum
{
    RESET = 0U,
    SET = 1U
} FlagStatus, ITStatus;

#define E_OK 0
#define E_TMOUT (-1)

#ifndef XST_SUCCESS
#define XST_SUCCESS 0L
#endif

#ifndef XST_FAILURE
#define XST_FAILURE 1L
#endif

#ifdef __cplusplus
}
#endif

#endif /* BASIC_STATE_H */
