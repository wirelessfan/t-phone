/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : record.h
Description : AP diagnostic record formatting.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_RECORD_H
#define U560_AP_DIAG_RECORD_H

#include <stdint.h>

#include "usb_diag_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint16_t object;
    uint16_t schema;
    uint16_t frame_flags;
    uint16_t frame_version;
    uint32_t record_size;
} ap_diag_record_desc_t;

/*
 * Keep this declaration beside the typedef struct. ap_diag_schema_scan.py
 * reads it to generate the matching bwSerial schema and object/schema index.
 *
 * AP_DIAG_SCHEMA    → v1 32-byte frame header (CRC, seq, session – heavier).
 * AP_DIAG_SCHEMA_V2 → v2 12-byte frame header (no CRC, preferred for simple records).
 */
#define AP_DIAG_SCHEMA(symbol, type, object_id, schema_id) \
    static const ap_diag_record_desc_t symbol __attribute__((unused)) = { \
        (uint16_t)(object_id), (uint16_t)(schema_id), \
        USB_DIAG_V1_FLAG_NONE, 1U, (uint32_t)sizeof(type) \
    }

#define AP_DIAG_SCHEMA_V2(symbol, type, object_id, schema_id) \
    static const ap_diag_record_desc_t symbol __attribute__((unused)) = { \
        (uint16_t)(object_id), (uint16_t)(schema_id), \
        USB_DIAG_V1_FLAG_NONE, 2U, (uint32_t)sizeof(type) \
    }

/*
 * Task/ISR-safe synchronous emit. ISR callers must run at a priority permitted
 * to call FreeRTOS FromISR APIs. USB transfer remains deferred to usb_diag_task.
 */
int ap_diag_record_emit(const ap_diag_record_desc_t *desc, const void *record);

#define AP_DIAG_EMIT(schema_symbol, record_ptr) \
    ap_diag_record_emit(&(schema_symbol), (record_ptr))

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_RECORD_H */
