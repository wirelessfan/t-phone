/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_ota.h
Description : OTA package layout and Recovery update state.
History:
***************************************************************************/

#ifndef RECOVERY_OTA_H
#define RECOVERY_OTA_H

#include <stdint.h>

#define OTA_MAGIC                 "BLUEWAVEMIFIOTA"
#define OTA_MAGIC_SIZE            16U
#define OTA_HEADER_SIZE           668U
#define OTA_PARTITION_COUNT       8U

#define NOR_FLASH_SIZE            0x01000000U

#define OTA_FLASH_OFFSET          0x00B00000U
#define OTA_FLASH_SIZE            0x00480000U
#define OTA_FLASH_SECTOR_SIZE     0x00001000U
#define OTA_FLAG_OFFSET           OTA_FLASH_OFFSET
#define OTA_FLAG_SIZE             0x00001000U
#define OTA_FLAG_BACKUP_OFFSET    (OTA_FLAG_OFFSET + OTA_FLAG_SIZE)
#define OTA_FLAG_BACKUP_SIZE      0x00001000U
#define OTA_PACKAGE_OFFSET        (OTA_FLAG_BACKUP_OFFSET + OTA_FLAG_BACKUP_SIZE)
#define OTA_PACKAGE_MAX_SIZE      (OTA_FLASH_SIZE - OTA_FLAG_SIZE - OTA_FLAG_BACKUP_SIZE)
/* Single diff payload limit, constrained by updater DMA buffer memory. */
#define OTA_DIFF_MAX_SIZE         0x003F0000U
#define OTA_BACKUP_MAX_SIZE       OTA_PACKAGE_MAX_SIZE
#define OTA_BACKUP_META_MAGIC     0x49425742U /* BWBI */
#define OTA_BACKUP_META_VERSION   1U
#define OTA_BACKUP_FLAG_LZ4       1U

#define RECOVERY_IMAGE_MAX_SIZE   (256U * 1024U)
#define RECOVERY_MAX_IMAGE_SIZE   (4U * 1024U * 1024U)
#define OTA_MAX_RETRY_COUNT       5U

typedef enum
{
    OTA_PART_CM3 = 0,
    OTA_PART_NV = 1,
    OTA_PART_PS = 2,
    OTA_PART_PHY = 3,
    OTA_PART_AP_ROOTFS = 4,
    OTA_PART_AP_KERNEL = 5,
    OTA_PART_RESERVED_0 = 6,
    OTA_PART_RESERVED_1 = 7,
    OTA_PART_NONE = 0xFFFFFFFFU
} ota_partition_id_t;

typedef enum
{
    OTA_MODE_NORMAL = 0,
    OTA_MODE_OTA = 1
} ota_mode_t;

typedef enum
{
    OTA_IMAGE_UNKNOWN = 0,
    OTA_IMAGE_DONE = 1,
    OTA_IMAGE_UPGRADING_START = 2,
    OTA_IMAGE_UPGRADING_SAVE = 3,
    OTA_IMAGE_NV_DATA_ERASING = 4
} ota_image_state_t;

typedef enum
{
    OTA_STATE_UNKNOWN = 0,
    OTA_STATE_PENDING_SUCCESS = 1,
    OTA_STATE_CONFIRMED_SUCCESS = 2,
    OTA_STATE_FAILED = 3
} ota_state_t;

typedef enum
{
    OTA_FAIL_NONE = 0,
    OTA_FAIL_MAGIC_INVALID,
    OTA_FAIL_HEADER_CRC,
    OTA_FAIL_SIGN_VERIFY,
    OTA_FAIL_PACKAGE_SIZE,
    OTA_FAIL_DIFF_CHECK,
    OTA_FAIL_PATCH,
    OTA_FAIL_NEW_IMAGE_SHA,
    OTA_FAIL_FLASH_ERASE,
    OTA_FAIL_FLASH_WRITE,
    OTA_FAIL_FLASH_VERIFY,
    OTA_FAIL_RECOVERY_RETRY_EXCEEDED,
    OTA_FAIL_BACKUP_SIZE,
    OTA_FAIL_BACKUP_COMPRESS,
    OTA_FAIL_BACKUP_META_VERIFY,
    OTA_FAIL_BACKUP_READ,
    OTA_FAIL_BACKUP_DECOMPRESS,
    OTA_FAIL_BACKUP_IMAGE_SHA,
    OTA_FAIL_UNKNOWN
} ota_fail_cause_t;

typedef struct
{
    uint32_t offset;
    uint32_t size;
    uint32_t old_image_size;
    uint8_t ota_sha[32];
    uint8_t new_image_sha[32];
} ota_partition_info_t;

typedef struct
{
    uint8_t magic[16];
    uint32_t ota_type;
    uint32_t version_major;
    uint32_t version_minor;
    uint32_t version_patch;
    uint32_t package_size;
    uint32_t header_crc;
    ota_partition_info_t partitions[OTA_PARTITION_COUNT];
    uint32_t updater_offset;
    uint32_t updater_size;
    uint32_t sign_enable;
    uint32_t sign_offset;
    uint32_t sign_size;
} ota_header_t;

typedef struct
{
    uint8_t magic[16];
    uint32_t mode;
    uint32_t updater_addr;
    uint32_t updater_size;
    uint32_t curr_partition;
    uint32_t curr_image_state;
    uint32_t ota_state;
    uint32_t fail_cause;
    uint32_t recovery_retry_count;
} ota_boot_flag_t;

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t flags;
    uint32_t part_id;
    uint32_t image_size;
    uint32_t stored_size;
    uint8_t image_sha[32];
    uint32_t header_crc;
} ota_backup_meta_t;

typedef struct
{
    uint32_t id;
    const char *name;
    uint32_t offset;
    uint32_t size;
} recovery_partition_t;

int recovery_main(void);

#endif /* RECOVERY_OTA_H */
