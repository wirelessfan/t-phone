/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_assert_store.h
Description : Persistent storage for CP assertion reports.
History:
***************************************************************************/

#ifndef U560_CP_ASSERT_STORE_H
#define U560_CP_ASSERT_STORE_H
#include <stdint.h>

#define U560_CP_ASSERT_SLOTS   4u
#define U560_CP_SEQUENCE_ATTR  0x73u

typedef struct {
    const void *data;
    uint32_t size;
} u560_cp_assert_file_t;

/* PS log, PHY log, PS reason, PHY reason, logInfo.txt (nonempty).
 * Four persistent slots /cp_assert/0..3. Task context, one writer only.
 * Deduplicate retained data only on startup without a new CP dump IRQ.
 * A new event must append even when its raw bytes match the last capture. */
int u560_cp_assert_store(const u560_cp_assert_file_t files[5], int deduplicate_retained);
void u560_cp_assert_store_report(void);
#endif
