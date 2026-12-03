/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_crash_store.c
Description : Persistent storage for AP crash records.
History:
***************************************************************************/

#include "ap_crash_store.h"
#include "basic_io.h"
#include "nand_lfs_port.h"
#include "u560_addr.h"
#include "u560_crash_info.h"

#include <stdio.h>
#include <string.h>

#define AP_CRASH_STORE_MAGIC       0x41504332u
#define AP_CRASH_STORE_CHECKPOINTS 4u
#define AP_CRASH_STORE_HASH_SEED   2166136261u
#define AP_CRASH_STORE_HASH_PRIME  16777619u
#define AP_CRASH_STORE_DIR         "/ap_crash"
#define AP_CRASH_STORE_STAGE       "/.ap_crash.pending"
#define AP_CRASH_STORE_PREVIOUS    "/.ap_crash.previous"
#define AP_CRASH_STORE_PUBLISH     "/.ap_crash.publish"
#define AP_CRASH_INFO_FILE         "logInfo.txt"
#define AP_CRASH_REPORT_FILE       "ap_crash.txt"

typedef struct
{
    uint32_t length;
    uint32_t checksum;
} ap_crash_checkpoint_t;

typedef struct
{
    u560_crash_info_t info;
    uint32_t magic;
    ap_crash_checkpoint_t checkpoints[AP_CRASH_STORE_CHECKPOINTS];
    char report[U560_AP_CRASH_RETAINED_SIZE - sizeof(u560_crash_info_t) - sizeof(uint32_t) -
                AP_CRASH_STORE_CHECKPOINTS * sizeof(ap_crash_checkpoint_t)];
} ap_crash_record_t;

_Static_assert(sizeof(ap_crash_record_t) == U560_AP_CRASH_RETAINED_SIZE,
               "AP crash storage size mismatch");

static volatile ap_crash_record_t s_record
    __attribute__((section(".ap_crash_retained")));
static u560_crash_info_t s_info;
static uint32_t s_length;
static uint32_t s_checksum;
static uint32_t s_next_checkpoint;

static uint32_t prvHashByte(uint32_t checksum, char ch)
{
    return (checksum ^ (uint8_t)ch) * AP_CRASH_STORE_HASH_PRIME;
}

static uint32_t prvHashInfo(void)
{
    const volatile unsigned char *bytes = (const volatile unsigned char *)&s_record.info;
    uint32_t checksum = AP_CRASH_STORE_HASH_SEED;

    for (size_t i = 0u; i < sizeof(s_record.info); i++)
    {
        checksum = prvHashByte(checksum, (char)bytes[i]);
    }
    return checksum;
}

static uint32_t prvValidLength(void)
{
    uint32_t info_checksum;

    if (s_record.magic != AP_CRASH_STORE_MAGIC)
    {
        return 0u;
    }

    info_checksum = prvHashInfo();
    for (uint32_t slot = AP_CRASH_STORE_CHECKPOINTS; slot > 0u; slot--)
    {
        uint32_t length = s_record.checkpoints[slot - 1u].length;
        uint32_t checksum = info_checksum;

        if ((length == 0u) || (length > sizeof(s_record.report)))
        {
            continue;
        }
        for (uint32_t i = 0u; i < length; i++)
        {
            checksum = prvHashByte(checksum, s_record.report[i]);
        }
        if (checksum == s_record.checkpoints[slot - 1u].checksum)
        {
            return length;
        }
    }
    return 0u;
}

int u560_ap_crash_store_begin(void)
{
    if (prvValidLength() != 0u)
    {
        return 0;
    }

    s_record.magic = 0u;
    for (uint32_t slot = 0u; slot < AP_CRASH_STORE_CHECKPOINTS; slot++)
    {
        s_record.checkpoints[slot].length = 0u;
    }
    s_length = 0u;
    u560_crash_info_capture(&s_info);
    s_record.info = s_info;
    s_checksum = prvHashInfo();
    s_next_checkpoint = 0u;
    __asm volatile("dsb sy" : : : "memory");
    s_record.magic = AP_CRASH_STORE_MAGIC;
    return 1;
}

void u560_ap_crash_store_putc(char ch)
{
    if (s_length < sizeof(s_record.report))
    {
        s_record.report[s_length++] = ch;
        s_checksum = prvHashByte(s_checksum, ch);
    }
}

void u560_ap_crash_store_checkpoint(void)
{
    /* Publish the length last so an interrupted update leaves the prior checkpoint. */
    if ((s_length != 0u) && (s_next_checkpoint < AP_CRASH_STORE_CHECKPOINTS))
    {
        s_record.checkpoints[s_next_checkpoint].checksum = s_checksum;
        __asm volatile("dsb sy" : : : "memory");
        s_record.checkpoints[s_next_checkpoint++].length = s_length;
        __asm volatile("dsb sy" : : : "memory");
    }
}

static int prvWriteFile(const char *path, const void *data, lfs_size_t size)
{
    lfs_file_t file;
    int result = lfs_file_open(&g_lfs_data, &file, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);

    if (result == LFS_ERR_OK)
    {
        lfs_ssize_t written = lfs_file_write(&g_lfs_data, &file, data, size);
        result = lfs_file_close(&g_lfs_data, &file);
        if (written != (lfs_ssize_t)size)
        {
            result = (written < 0) ? (int)written : LFS_ERR_IO;
        }
    }
    return result;
}

static int prvRemoveGroup(const char *dir)
{
    static const char *const files[] = { AP_CRASH_INFO_FILE, AP_CRASH_REPORT_FILE };
    char path[48];

    for (size_t i = 0u; i < sizeof(files) / sizeof(files[0]); i++)
    {
        (void)snprintf(path, sizeof(path), "%s/%s", dir, files[i]);
        int result = lfs_remove(&g_lfs_data, path);
        if ((result != LFS_ERR_OK) && (result != LFS_ERR_NOENT))
        {
            return result;
        }
    }
    int result = lfs_remove(&g_lfs_data, dir);
    return (result == LFS_ERR_NOENT) ? LFS_ERR_OK : result;
}

static int prvRecoverPrevious(void)
{
    struct lfs_info info;
    int result = lfs_stat(&g_lfs_data, AP_CRASH_STORE_PREVIOUS, &info);

    if (result != LFS_ERR_OK)
    {
        return (result == LFS_ERR_NOENT) ? LFS_ERR_OK : result;
    }
    result = lfs_stat(&g_lfs_data, AP_CRASH_STORE_DIR, &info);
    if (result == LFS_ERR_NOENT)
    {
        return lfs_rename(&g_lfs_data, AP_CRASH_STORE_PREVIOUS, AP_CRASH_STORE_DIR);
    }
    return (result == LFS_ERR_OK) ? prvRemoveGroup(AP_CRASH_STORE_PREVIOUS) : result;
}

/* A mixed directory stays in place. Publish the report last so it always
 * identifies a complete pair, including after a power cut between renames. */
static int prvFinishMixedPublish(void)
{
    struct lfs_info info;
    int ret = lfs_stat(&g_lfs_data, AP_CRASH_STORE_PUBLISH, &info);
    if (ret == LFS_ERR_NOENT) return 0;
    if (ret < 0) return ret;
    ret = lfs_stat(&g_lfs_data, AP_CRASH_STORE_PUBLISH "/" AP_CRASH_INFO_FILE, &info);
    if (ret == 0)
    {
        ret = lfs_remove(&g_lfs_data, AP_CRASH_STORE_DIR "/" AP_CRASH_REPORT_FILE);
        if (ret < 0 && ret != LFS_ERR_NOENT) return ret;
        ret = lfs_removeattr(&g_lfs_data, AP_CRASH_STORE_DIR, AP_CRASH_EVENT_ID_ATTR);
        if (ret < 0 && ret != LFS_ERR_NOATTR) return ret;
        ret = lfs_rename(&g_lfs_data, AP_CRASH_STORE_PUBLISH "/" AP_CRASH_INFO_FILE,
                         AP_CRASH_STORE_DIR "/" AP_CRASH_INFO_FILE);
        if (ret < 0) return ret;
    }
    if (ret < 0 && ret != LFS_ERR_NOENT) return ret;
    ret = lfs_rename(&g_lfs_data, AP_CRASH_STORE_PUBLISH "/" AP_CRASH_REPORT_FILE,
                     AP_CRASH_STORE_DIR "/" AP_CRASH_REPORT_FILE);
    if (ret == LFS_ERR_NOENT)
    {
        ret = lfs_stat(&g_lfs_data, AP_CRASH_STORE_DIR "/" AP_CRASH_REPORT_FILE, &info);
    }
    if (ret < 0) return ret;
    return lfs_remove(&g_lfs_data, AP_CRASH_STORE_PUBLISH);
}

static int prvPublishGroup(void)
{
    lfs_dir_t dir;
    struct lfs_info info;
    int result = lfs_dir_open(&g_lfs_data, &dir, AP_CRASH_STORE_DIR);

    if (result == LFS_ERR_OK)
    {
        while ((result = lfs_dir_read(&g_lfs_data, &dir, &info)) > 0)
        {
            if ((strcmp(info.name, ".") != 0) && (strcmp(info.name, "..") != 0) &&
                ((info.type != LFS_TYPE_REG) || ((strcmp(info.name, AP_CRASH_INFO_FILE) != 0) &&
                                                 (strcmp(info.name, AP_CRASH_REPORT_FILE) != 0))))
            {
                result = LFS_ERR_NOTEMPTY;
                break;
            }
        }
        int closed = lfs_dir_close(&g_lfs_data, &dir);
        if (closed == 0 && result == LFS_ERR_NOTEMPTY)
        {
            result = lfs_rename(&g_lfs_data, AP_CRASH_STORE_STAGE, AP_CRASH_STORE_PUBLISH);
            return result == 0 ? prvFinishMixedPublish() : result;
        }
        if (result != LFS_ERR_OK || closed != LFS_ERR_OK)
        {
            return (result != LFS_ERR_OK) ? result : closed;
        }
        result = lfs_rename(&g_lfs_data, AP_CRASH_STORE_DIR, AP_CRASH_STORE_PREVIOUS);
    }
    else if (result == LFS_ERR_NOENT)
    {
        result = LFS_ERR_OK;
    }
    return (result == LFS_ERR_OK) ? lfs_rename(&g_lfs_data, AP_CRASH_STORE_STAGE, AP_CRASH_STORE_DIR) : result;
}

static int prvSaveGroup(uint32_t length)
{
    char info[U560_CRASH_INFO_TEXT_SIZE];
    s_info = s_record.info;
    int size = u560_crash_info_format(info, sizeof(info), &s_info, NULL);
    if (size < 0)
    {
        return LFS_ERR_INVAL;
    }
    int result = prvRemoveGroup(AP_CRASH_STORE_STAGE);
    if (result == LFS_ERR_OK)
    {
        result = lfs_mkdir(&g_lfs_data, AP_CRASH_STORE_STAGE);
    }
    if (result == LFS_ERR_OK)
    {
        result = prvWriteFile(AP_CRASH_STORE_STAGE "/" AP_CRASH_INFO_FILE, info, (lfs_size_t)size);
    }
    if (result == LFS_ERR_OK)
    {
        result = prvWriteFile(AP_CRASH_STORE_STAGE "/" AP_CRASH_REPORT_FILE, (const void *)s_record.report, length);
    }
    return (result == LFS_ERR_OK) ? prvPublishGroup() : result;
}

void u560_ap_crash_store_pending(void)
{
    uint32_t length = prvValidLength();

    if (!g_lfs_data_mounted)
    {
        if (length != 0u)
        {
            io_printf("AP crash pending: /data unavailable\r\n");
        }
        return;
    }
    int result = prvRecoverPrevious();
    if (result == 0)
    {
        result = prvFinishMixedPublish();
    }
    if (result == LFS_ERR_OK && length == 0u)
    {
        return;
    }
    if (result == LFS_ERR_OK)
    {
        result = prvSaveGroup(length);
    }
    if (result != LFS_ERR_OK)
    {
        (void)prvRecoverPrevious();
        io_printf("AP crash pending: /data save failed (%d)\r\n", result);
        return;
    }

    s_record.magic = 0u;
    __asm volatile("dsb sy" : : : "memory");
    volatile unsigned char *bytes = (volatile unsigned char *)&s_record;
    for (size_t i = 0u; i < sizeof(s_record); i++)
    {
        bytes[i] = 0u;
    }
    memset(&s_info, 0, sizeof(s_info));
    __asm volatile("dsb sy" : : : "memory");
    (void)prvRecoverPrevious();
    io_printf("AP crash saved: /data%s/%s\r\n", AP_CRASH_STORE_DIR, AP_CRASH_REPORT_FILE);
}
