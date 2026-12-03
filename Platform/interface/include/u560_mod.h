/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_mod.h
Description : U560 module SDK interfaces.
History:
***************************************************************************/

#ifndef U560_MOD_H
#define U560_MOD_H

#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Task context. I/O returns a byte count, zero when busy, negative on failure. */
int u560_uart_read(void *data, size_t capacity);
int u560_uart_write(const void *data, size_t size);
int u560_uart_on_rx(void (*notify_from_isr)(void *), void *arg);
/* Returns 0 in normal mode, the positive factory flag, or -1 if unavailable. */
int u560_get_factory_mode( void );
int u560_usb_session(uint32_t *session);
int u560_usb_read(uint32_t session, void *data, size_t capacity);
int u560_usb_write(uint32_t session, const void *data, size_t size);
/* Call once from the product entry to enable the ifconfig and ping commands. */
void u560_netmgr_register_cli( void );

int u560_at_command(const char *command, uint32_t timeout_ms, char *reply, size_t capacity);
void u560_at_on_urc(void (*handler)(int, const char *, void *), void *arg);
int u560_data_read(const char *path, void *data, size_t capacity);
int u560_data_write(const char *path, const void *data, size_t size);
#if ( ENABLE_U560_OTA == 1 )
int u560_ota_begin(uint32_t size);
int u560_ota_write(uint32_t offset, const void *data, uint32_t size);
int u560_ota_verify(uint32_t size);
int u560_ota_install(void);
#if ( ENABLE_U560_HTTP == 1 )
int u560_ota_check(void);
int u560_ota_download(void);
#endif
int u560_ota_result(uint32_t *state, uint32_t *cause);
void u560_ota_before_reboot(void (*hook)(void));
#endif

typedef enum {
    U560_LOG_OFF, U560_LOG_ERROR, U560_LOG_WARN, U560_LOG_INFO,
    U560_LOG_DEBUG, U560_LOG_VERBOSE
} u560_log_level_t;
typedef enum {
    U560_LOG_GLOBAL, U560_LOG_UART, U560_LOG_USB, U560_LOG_AT, U560_LOG_MODEM,
    U560_LOG_OTA, U560_LOG_DRIVER, U560_LOG_GROUP_COUNT
} u560_log_group_t;
int u560_log_set(u560_log_group_t group, u560_log_level_t level);
int u560_log_get(u560_log_group_t group);
void u560_log_reset(u560_log_group_t group);
void u560_log_printf(u560_log_group_t group, u560_log_level_t level,
                     const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int u560_log_save(void);
int u560_log_restore(void);
int u560_log_read(char *out, size_t capacity);
uint32_t u560_log_dropped(void);

int u560_gpio_config(unsigned int pin, int output);
int u560_gpio_read(unsigned int pin);
int u560_gpio_write(unsigned int pin, int value);

/* Optional drivers return -2 when omitted. Board owns pinmux and supply. */
int u560_sdio_init(uint16_t host);
int u560_sdio_byte(uint8_t write, uint8_t function, uint32_t address, uint8_t *value);
int u560_eth_set_address(const char *ip, const char *netmask);
int u560_lcd_init(void);
int u560_lcd_flush(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                   const uint16_t *pixels, uint32_t count);

#ifdef __cplusplus
}
#endif
#endif
