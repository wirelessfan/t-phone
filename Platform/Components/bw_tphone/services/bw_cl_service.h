/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_cl_service.h
Description : LittleFS-backed Call Log service for U560 T-Phone.
***************************************************************************/
#ifndef BW_CL_SERVICE_H
#define BW_CL_SERVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BW_CL_MAX_ENTRIES 80u

typedef enum {
    BW_CL_FILTER_ALL = 0,
    BW_CL_MISSED     = 1,
    BW_CL_DIALED     = 2,
    BW_CL_RECEIVED   = 3
} bw_cl_type_t;

typedef struct {
    uint32_t id;
    uint8_t  type;
    uint8_t  seen;
    uint16_t rsv;
    uint32_t timestamp_s;
    uint32_t duration_s;
    char     number[24];
    char     name[40];
} bw_cl_entry_t;

void     bw_cl_init(void);
void     bw_cl_add(bw_cl_type_t type, const char *number, uint32_t timestamp_s, uint32_t duration_s);
uint32_t bw_cl_count(bw_cl_type_t filter);
int      bw_cl_get(bw_cl_type_t filter, uint32_t idx, bw_cl_entry_t *out);
uint32_t bw_cl_unread_missed_count(void);
void     bw_cl_mark_all_seen(void);
void     bw_cl_clear(void);

#ifdef __cplusplus
}
#endif

#endif /* BW_CL_SERVICE_H */
