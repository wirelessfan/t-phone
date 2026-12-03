/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_drivers.c
Description : SDK access to U560 peripheral drivers.
History:
***************************************************************************/

#include "u560_mod.h"
#include "gpio_pad.h"
#if U560_MOD_SDIO
#include "sdio_hal.h"
static SdioDrvIns xHost;
static int xHostReady;

/* The generic host keeps the native card's negotiated speed. */
uint8_t g_sd_degrade_uhs;
#endif
#if U560_MOD_LCD
#include "spi_lcd.h"
#endif
#if ENABLE_U560_ETHERNET
#include "u560_eth_netif.h"
#endif

int u560_sdio_init(uint16_t host)
{
#if U560_MOD_SDIO
    Sd_Dev_Config *config = SdioDev_LookupConfig(host);
    xHostReady = 0;
    if (!config || Sd_Dev_CfgInitialize(&xHost, config, config->BaseAddress) != SDIO_SUCCESS ||
        Sd_Dev_CardInitialize(&xHost) != SDIO_SUCCESS) {
        return -1;
    }
    xHostReady = 1;
    return 0;
#else
    return -2;
#endif
}

int u560_sdio_byte(uint8_t write, uint8_t function, uint32_t address, uint8_t *value)
{
#if U560_MOD_SDIO
    if (!xHostReady || !value || function > 7U || address > 0x1FFFFU || write > 1U) {
        return -1;
    }
    return Sd_Dev_SdioRWByte(&xHost, write, function, address, write ? *value : 0U, value);
#else
    return -2;
#endif
}

int u560_eth_set_address(const char *ip, const char *netmask)
{
#if ENABLE_U560_ETHERNET
    return ip && netmask ? eth_netif_set_lan_addr(ip, netmask) : -1;
#else
    return -2;
#endif
}

int u560_lcd_init(void)
{
#if U560_MOD_LCD
    return lcd_init();
#else
    return -2;
#endif
}

int u560_lcd_flush(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                   const uint16_t *pixels, uint32_t count)
{
#if U560_MOD_LCD
    SPI_LCD_AREA area = {x1, y1, x2, y2};
    if (!pixels || x2 < x1 || y2 < y1 ||
        (uint64_t)(x2 - x1 + 1U) * (y2 - y1 + 1U) != count) {
        return -1;
    }
    return lcd_flush(&area, pixels, count);
#else
    return -2;
#endif
}

int u560_gpio_config(unsigned int pin, int output)
{
    if (pin >= GPIO_PIN_MAX || (output != 0 && output != 1)) {
        return -1;
    }
    gpio_af_set(pin, GPIO_PAD_0);
    gpio_mode_set(pin, output ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT, GPIO_NO_PDPU, GPIO_LOW_SLEW_RATE);
    if (output) {
        gpio_output_options_set(pin, GPIO_OTYPE_PP);
    }
    return 0;
}

int u560_gpio_read(unsigned int pin)
{
    uint32_t value;
    if (pin >= GPIO_PIN_MAX) {
        return -1;
    }
    gpio_read(pin, &value);
    return value != 0U;
}

int u560_gpio_write(unsigned int pin, int value)
{
    if (pin >= GPIO_PIN_MAX || (value != 0 && value != 1)) {
        return -1;
    }
    gpio_write(pin, (uint32_t)value);
    return 0;
}
