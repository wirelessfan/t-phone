/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_flash.h
Description : Recovery access to NOR flash.
History:
***************************************************************************/

#ifndef RECOVERY_FLASH_H
#define RECOVERY_FLASH_H

#include "recovery_ota.h"

#include <stdint.h>

int recovery_flash_init(void);
int recovery_flash_read(uint32_t addr, void *buf, uint32_t len);
int recovery_flash_write(uint32_t addr, const void *buf, uint32_t len);
int recovery_flash_erase(uint32_t addr, uint32_t len);

const recovery_partition_t *recovery_partition_find(uint32_t id);
int recovery_nv_data_erase(void);

int recovery_flag_read(ota_boot_flag_t *flag);
int recovery_flag_read_backup(ota_boot_flag_t *flag);
int recovery_flag_write(const ota_boot_flag_t *flag);
int recovery_flag_write_backup(const ota_boot_flag_t *flag);
int recovery_flag_set_failed(ota_boot_flag_t *flag, uint32_t fail_cause);
int recovery_flag_set_pending_success(ota_boot_flag_t *flag);
int recovery_flag_inc_retry_count(ota_boot_flag_t *flag);

int recovery_flash_sha256(uint32_t addr, uint32_t len, uint8_t out[32]);

#endif /* RECOVERY_FLASH_H */
