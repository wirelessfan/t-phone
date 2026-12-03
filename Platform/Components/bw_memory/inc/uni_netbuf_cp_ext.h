/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uni_netbuf_cp_ext.h
Description : Network buffer pool expansion using CP memory.
History:
***************************************************************************/

#ifndef UNI_NETBUF_CP_EXT_H
#define UNI_NETBUF_CP_EXT_H

#include <stdint.h>

#include "u560_addr.h"

enum {
    UNI_NETBUF_CP_EXT_OK = 0,
    UNI_NETBUF_CP_EXT_UNSUPPORTED = -1,
    UNI_NETBUF_CP_EXT_INVALID = -2,
    UNI_NETBUF_CP_EXT_BUSY = -3,
    UNI_NETBUF_CP_EXT_CONFLICT = -4,
    UNI_NETBUF_CP_EXT_MAP_FAILED = -5
};

typedef struct {
    uint32_t start_addr;
    uint32_t len;
    uint32_t slots;
    uint32_t metadata_bytes;
    int32_t last_result;
} uni_netbuf_cp_ext_diag;

/* Task context only. Start is 64-byte aligned; length determines slot count
 * and must not exceed U560_CP_MAINBUF_EXT_MAX_SIZE (2 MiB).
 * Permanent once accepted; identical grants are idempotent.
 * Nodes and payload both live in the grant; no FreeRTOS heap allocation. */
int uni_netbuf_extend_main_from_cp(uint32_t start_addr, uint32_t len);
void uni_netbuf_cp_ext_get_diag(uni_netbuf_cp_ext_diag *diag);
/* Entire range must be inside a single extension payload slot. */
int uni_netbuf_cp_ext_contains(const void *ptr, uint32_t len);

#endif
