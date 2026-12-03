/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_mod.c
Description : U560 module SDK interfaces.
History:
***************************************************************************/

#include "u560_mod.h"
#include "bsp_uart.h"
#if ( ENABLE_U560_OTA == 1 )
    #include "bw_ota.h"
#endif
#include "nand_lfs_port.h"
#include "u560_at_broker.h"
#include "u560_vserial.h"
#include "poweroff_charge_internal.h"
#include <limits.h>

int u560_get_factory_mode( void )
{
    const volatile chip_common_mem_share_ctl_t * shared = getChipCommonMemShrCtrl();

    return pwr_common_shared_memory_valid( shared ) ? shared->ucFtmode : -1;
}

int u560_uart_read(void *data, size_t capacity)
{
    size_t count = 0;
    char *bytes = data;
    if (!data || capacity > INT_MAX) {
        return -1;
    }
    while (count < capacity && bsp_uart_getc_nonblock(&bytes[count])) {
        count++;
    }
    bsp_uart_rx_irq_rearm();
    return (int)count;
}

int u560_uart_write(const void *data, size_t size)
{
    if (!data || size > INT_MAX) {
        return -1;
    }
    bsp_uart_host_write(data, size);
    return (int)size;
}

int u560_uart_on_rx(void (*notify_from_isr)(void *), void *arg)
{
    return bsp_uart_rx_notify_register(notify_from_isr, arg);
}

int u560_at_command(const char *command, uint32_t timeout_ms, char *reply, size_t capacity)
{
    return u560_at_broker_send_wait(U560_VSERIAL_LINE_AT, command, timeout_ms, 20U,
                                    reply, capacity);
}

void u560_at_on_urc(void (*handler)(int, const char *, void *), void *arg)
{
    u560_at_broker_set_urc_handler(handler, arg);
}

static int prvClose(lfs_file_t *file, int result)
{
    int close_result = lfs_file_close(&g_lfs_data, file);
    return result < 0 ? result : (close_result < 0 ? close_result : result);
}

int u560_data_read(const char *path, void *data, size_t capacity)
{
    lfs_file_t file;
    if (!path || !data || capacity > INT_MAX || !g_lfs_data_mounted) {
        return -1;
    }
    int rc = lfs_file_open(&g_lfs_data, &file, path, LFS_O_RDONLY);
    if (rc < 0) {
        return rc;
    }
    return prvClose(&file, lfs_file_read(&g_lfs_data, &file, data, capacity));
}

int u560_data_write(const char *path, const void *data, size_t size)
{
    lfs_file_t file;
    if (!path || !data || size > INT_MAX || !g_lfs_data_mounted) {
        return -1;
    }
    int rc = lfs_file_open(&g_lfs_data, &file, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);
    if (rc < 0) {
        return rc;
    }
    return prvClose(&file, lfs_file_write(&g_lfs_data, &file, data, size));
}

#if ( ENABLE_U560_OTA == 1 )
int u560_ota_begin(uint32_t size)
{
    char error[64];
    return mifi_ota_package_begin(size, error, sizeof(error));
}

int u560_ota_write(uint32_t offset, const void *data, uint32_t size)
{
    char error[64];
    return mifi_ota_package_write(offset, data, size, error, sizeof(error));
}

int u560_ota_verify(uint32_t size)
{
    char error[64];
    ota_header_t header;
    return mifi_ota_package_finish(size, &header, error, sizeof(error));
}

int u560_ota_install(void)
{
    char error[64];
    ota_header_t header;
    return mifi_ota_start_from_staged_package(&header, error, sizeof(error));
}

#if ( ENABLE_U560_HTTP == 1 )
int u560_ota_check(void)
{
#if ( ENABLE_U560_OTA_HTTP == 1 )
    char error[64];
    return mifi_ota_http_check_start(error, sizeof(error));
#else
    return -1;
#endif
}

int u560_ota_download(void)
{
#if ( ENABLE_U560_OTA_HTTP == 1 )
    char error[64];
    return mifi_ota_http_start_cached(error, sizeof(error));
#else
    return -1;
#endif
}
#endif
#endif
