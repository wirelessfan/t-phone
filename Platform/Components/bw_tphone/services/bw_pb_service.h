/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_pb_service.h
Description : LittleFS-backed Phonebook service for U560 T-Phone.
***************************************************************************/
#ifndef BW_PB_SERVICE_H
#define BW_PB_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BW_PB_MAX_ENTRIES 120u
#define BW_PB_NAME_MAX    40u
#define BW_PB_NUM_MAX     24u

typedef struct {
    uint32_t id;
    char     name[BW_PB_NAME_MAX];
    char     number[BW_PB_NUM_MAX];
    uint8_t  speed_dial; /* 0=none, 1..3 = M1..M3 */
    uint8_t  rsv[3];
} bw_pb_entry_t;

void     bw_pb_init(void);
uint32_t bw_pb_count(void);
int      bw_pb_get(uint32_t idx, bw_pb_entry_t *out);
int      bw_pb_get_by_id(uint32_t id, bw_pb_entry_t *out);
uint32_t bw_pb_add(const char *name, const char *number, uint8_t speed_dial);
int      bw_pb_update(uint32_t id, const char *name, const char *number, uint8_t speed_dial);
int      bw_pb_delete(uint32_t id);
int      bw_pb_find_by_number(const char *number, bw_pb_entry_t *out);
int      bw_pb_find_by_speed_dial(uint8_t slot, bw_pb_entry_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BW_PB_SERVICE_H */
