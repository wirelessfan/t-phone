/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_assert_reason.h
Description : Decoding of CP assertion reasons.
History:
***************************************************************************/

#ifndef U560_CP_ASSERT_REASON_H
#define U560_CP_ASSERT_REASON_H
#include <stddef.h>
#include <stdint.h>

/* Bounded text extraction; framed input must be one complete CPLOG frame.
 * Returns output bytes, excluding the NUL terminator. Missing/malformed => 0. */
size_t u560_cp_assert_reason_text(char *dst, size_t capacity,
                                 const void *data, uint32_t size, int framed);
#endif
