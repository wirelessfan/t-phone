/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sd.h
Description : SD card initialization and power control.
History:
***************************************************************************/

#ifndef SD_H_
#define SD_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "sdio_hal.h"
#include <stdint.h>

int32_t sd_init(uint16_t device_id);
int32_t sd_reinit(void);
void sd_shutdown(void);
int sd_set_vddio_mv(uint32_t mv);
int32_t sd_read_blocks(uint32_t sector, uint8_t *buf, uint32_t count);
int32_t sd_write_blocks(uint32_t sector, const uint8_t *buf, uint32_t count);
uint32_t sd_get_sector_count(void);
SdioDrvIns *sd_get_instance(void);
int sd_card_present(void);

#ifdef __cplusplus
}
#endif

#endif /* SD_H_ */
