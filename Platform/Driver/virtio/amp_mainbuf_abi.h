/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : amp_mainbuf_abi.h
Description : Shared AMP main buffer layout.
History:
***************************************************************************/

#ifndef AMP_MAINBUF_ABI_H
#define AMP_MAINBUF_ABI_H

#include <stdint.h>

/* Keep byte-for-byte identical to CP amp/inc/amp_mainbuf_abi.h.
 * The header ends before the existing sync request at offset 0x80. */
#define AMP_MAINBUF_MAGIC_OFFSET  0x05cu
#define AMP_MAINBUF_REGION_OFFSET 0x060u
#define AMP_MAINBUF_MAGIC_V1      0x4d424601u
#define AMP_MAINBUF_CP_BASE       0x50000000u
#define AMP_MAINBUF_CP_END        0x51700000u

typedef struct amp_mainbuf_region_tag {
    uint32_t addr; /* 64-byte aligned, not necessarily section-aligned. */
    uint32_t size; /* Actual bytes granted by CP, typically about 512 KiB. */
} amp_mainbuf_region_t;

#endif