/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : spi_lcd.h
Description : SPI LCD panel control.
History:
***************************************************************************/

#ifndef SPI_LCD_H
#define SPI_LCD_H

#include "spi.h"
#include "basic_types.h"

#define  LCD_CMD_SIZE          0x100

#define  GC9106_LCD_WIDTH      128
#define  GC9106_LCD_HEIGHT     160

#define  ST7735S_LCD_WIDTH     128
#define  ST7735S_LCD_HEIGHT    128
/* ST7735S GRAM window offsets, see uboot st7735s.c lcd_panel_st7735s */
#define  ST7735S_LEFT_OFFSET   2
#define  ST7735S_TOP_OFFSET    3

// cmd
#define  SLPIN          0x10
#define  SLPOUT         0x11

#define  DISPOFF        0x28
#define  DISPON         0x29

#define  RDDID          0x04
#define  RDID1          0xDA


// 常用的颜色
#define RED         0xf800
#define GREEN       0x07e0
#define BLUE        0x001f
#define WHITE       0xffff
#define BLACK       0x0000
#define YELLOW      0xFFE0
#define PURPLE      0xF81F
#define CYAN        0x07FF

#define SPI_LCD_FREQ_DIV_CR8_DEFAULT        (16)
#define SPI_LCD_FREQ_DIV_CR8_32DFS          (2)
#define SPI_LCD_FREQ_DIV_CR8_DMA            (10)
#define SPI_LCD_FREQ_DIV_CR8_FLASH_READ     (8)

#define LCD_PANEL_ST7735S    1
#define LCD_PANEL_JM         2
#define LCD_PANEL_NV3023B    3

#ifndef LCD_PANEL_TYPE
#define LCD_PANEL_TYPE       LCD_PANEL_ST7735S
#endif

#ifndef LCD_DCX_GPIO
#define LCD_DCX_GPIO                       (14u)
#endif
#ifndef LCD_RESET_GPIO
#define LCD_RESET_GPIO                     (15u)
#endif
#ifndef LCD_BACKLIGHT_GPIO
#define LCD_BACKLIGHT_GPIO                 (73u)
#endif

#ifndef SPI_LCD_BUS_PIN_FIRST
#define SPI_LCD_BUS_PIN_FIRST              (62u)
#endif
#ifndef SPI_LCD_BUS_PIN_LAST
#define SPI_LCD_BUS_PIN_LAST               (65u)
#endif

/** lcd object type */
typedef struct spi_lcd_t {
    uint8_t spi_master;
    uint8_t cs;
    uint32_t width;
    uint32_t height;
    uint32_t spi_freq;
    uint8_t write_buf[3 + LCD_CMD_SIZE];
} SPI_LCD_DEF, *SPI_LCD_DEF_PTR;

typedef struct {
    uint16_t x1;
    uint16_t y1;
    uint16_t x2;
    uint16_t y2;
} SPI_LCD_AREA;

typedef struct {
    uint16_t width;
    uint16_t height;
} SPI_LCD_RESOLUTION;

typedef struct spi_lcd_init_cmd {
    uint8_t cmd;
    uint8_t data[16];
    uint8_t len;
    uint8_t seq_type;
    uint16_t delay_ms;
} SPI_LCD_INIT_CMD;

typedef struct spi_lcd_panel_desc {
    const char *name;
    uint16_t width;
    uint16_t height;
    uint16_t left_offset;
    uint16_t top_offset;
    uint8_t rgb;
    uint16_t freq_div;
    const SPI_LCD_INIT_CMD *init_seq;
    uint32_t init_seq_len;
} SPI_LCD_PANEL_DESC;

const SPI_LCD_PANEL_DESC *lcd_get_panel(void);

#define SPI_LCD_DEF(name, spi_master_id, cs_line, w, h) \
    SPI_LCD_DEF __ ## name = {                   \
        .spi_master = spi_master_id,               \
        .cs = cs_line,                       \
        .width = w,                         \
        .height = h,                        \
    };                               \
    SPI_LCD_DEF_PTR name = &__ ## name               \


int lcd_init(void);
int lcd_set_display_enabled(uint8_t enabled);
int lcd_set_sleep(uint8_t enabled);
int lcd_screen_off(void);
int lcd_screen_on(void);


int lcd_flush(const SPI_LCD_AREA *area,
                  const void *pixel_data,
                  uint32_t pixel_count);

int lcd_get_resolution(SPI_LCD_RESOLUTION *resolution);

void spi_lcd_backlight(uint32_t brightness);

uint32_t spi_lcd_get_id(SPI_LCD_DEF_PTR dev);

void lcd_fill_color(uint16_t color);

#endif

