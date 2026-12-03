/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : spi_lcd.c
Description : SPI LCD panel control.
History:
***************************************************************************/

#include "spi_lcd.h"
#include "dev_spi.h"
#include "dw_spi_dev.h"
#include "dw_spi_thansfer.h"
#include "dw_clk.h"
#include "basic_state.h"
#include "gpio_pad.h"

#define Command    0
#define Parameter  1

#define Write(type, value)      { \
    local_buf[0] = value;         \
    spi_send_cmd(dev, &cmd_xfer, type); \
}

static INLINE uint32_t align_up(uint32_t num, uint8_t align)
{
    return ((num+align-1)&(~(align-1)));
}

/**
 * @brief    spi flash spi send command to operate spi flash
 * @param[in]    xfer    spi transfer that need to transfer to spi device
 * @retval    0    success
 * @retval   -1    fail
 */
static int32_t spi_send_cmd(SPI_LCD_DEF_PTR dev, DEV_SPI_TRANSFER *xfer, uint32_t type)
{
    DEV_SPI_PTR spi_lcd;
    int32_t ercd = 0;

    spi_lcd = dw_spi_get_dev(dev->spi_master);

    gpio_write(LCD_DCX_GPIO, type);

    /* select device */
    spi_lcd->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID((uint32_t)dev->cs));
    ercd = spi_lcd->spi_control(SPI_CMD_TRANSFER_POLLING, CONV2VOID(xfer));
    /* deselect device */
    spi_lcd->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID((uint32_t)dev->cs));

    return ercd;
}

static void spi_lcd_bus_pinmux_init(void)
{
#if defined(SPI_LCD_BUS_USE_QSPI_DEFAULT_PADS) && (SPI_LCD_BUS_USE_QSPI_DEFAULT_PADS == 1)
    gpio_mode_set(PAD_QSPI_SHARE_CLK, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_HIGH_SLEW_RATE);
    gpio_af_set(PAD_QSPI_SHARE_CLK, GPIO_AF_1);

    gpio_mode_set(PAD_QSPI_SHARE_CS, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_HIGH_SLEW_RATE);
    gpio_af_set(PAD_QSPI_SHARE_CS, GPIO_AF_1);
#else
    uint32_t pin;

    for (pin = SPI_LCD_BUS_PIN_FIRST; pin <= SPI_LCD_BUS_PIN_LAST; pin++)
    {
        gpio_af_set(pin, GPIO_AF_2);
    }
#endif
}

/**
 * @brief    init spi lcd related interface
 * @retval    0    success
 * @retval   -1    fail
 */
static int32_t spi_lcd_hw_init(SPI_LCD_DEF_PTR dev, struct spi_desc *desc, const struct spi_init_param *param)
{
    int32_t ret = 0;

    dev->spi_freq = param->max_speed_hz;

#ifdef LCD_POWER_EN_GPIO
    gpio_mode_set(LCD_POWER_EN_GPIO, GPIO_MODE_AF, GPIO_NO_PDPU, GPIO_LOW_SLEW_RATE);
    gpio_output_options_set(LCD_POWER_EN_GPIO, GPIO_OTYPE_PP);
    gpio_af_set(LCD_POWER_EN_GPIO, GPIO_PAD_0);
    gpio_write(LCD_POWER_EN_GPIO, 1u);
    usleep(10000);
#endif

    ret = dw_spi_init(desc, param);
    if(ret != E_OK && ret != E_OPNED)
    {
        io_printf("dw_spi_init failed with error code %d\n", ret);
        return ret;
    }

    spi_lcd_bus_pinmux_init();

    gpio_mode_set(LCD_RESET_GPIO, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_HIGH_SLEW_RATE);
    gpio_af_set(LCD_RESET_GPIO, GPIO_PAD_0);

    gpio_mode_set(LCD_DCX_GPIO, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_HIGH_SLEW_RATE);
    gpio_af_set(LCD_DCX_GPIO, GPIO_PAD_0);

    gpio_mode_set(LCD_BACKLIGHT_GPIO, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_HIGH_SLEW_RATE);
    gpio_af_set(LCD_BACKLIGHT_GPIO, GPIO_PAD_0);

    return 0;
}

int32_t spi_lcd_display(SPI_LCD_DEF_PTR dev, uint32_t open)
{
    uint8_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] = (open == 0) ? DISPOFF : DISPON;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer, Command) != 0) {
        return -1;
    }

    return E_OK;
}

int32_t spi_lcd_sleep(SPI_LCD_DEF_PTR dev, uint32_t sleep)
{
    uint8_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] =  (sleep == 0) ? SLPIN : SLPOUT;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer, Command) != 0) {
        return -1;
    }

    return E_OK;
}

static void spi_lcd_reset(void)
{
    gpio_write(LCD_RESET_GPIO, 1);
    usleep(1000);
    gpio_write(LCD_RESET_GPIO, 0);
    usleep(10000);
    gpio_write(LCD_RESET_GPIO, 1);
    usleep(120000);
}

void spi_lcd_backlight(uint32_t brightness)
{
    gpio_write(LCD_BACKLIGHT_GPIO, brightness);
}

#if LCD_PANEL_TYPE == LCD_PANEL_ST7735S
/* ST7735S */
static const SPI_LCD_INIT_CMD st7735s_init_seq[] = {
    {0x11, {}, 0, 0, 120},                                   /* sleep out */

    /* frame control */
    {0xB1, {0x02, 0x35, 0x36}, 3, 2, 0},
    {0xB2, {0x02, 0x35, 0x36}, 3, 2, 0},
    {0xB3, {0x02, 0x35, 0x36, 0x02, 0x35, 0x36}, 6, 2, 0},
    {0xB4, {0x03}, 1, 0, 0},                                 /* inversion control */

    /* power control */
    {0xC0, {0xA2, 0x02, 0x84}, 3, 2, 0},
    {0xC1, {0xC5}, 1, 0, 0},
    {0xC2, {0x0D, 0x00}, 2, 2, 0},
    {0xC3, {0x8D, 0x2A}, 2, 2, 0},
    {0xC4, {0x8D, 0xEE}, 2, 2, 0},
    {0xC5, {0x0A}, 1, 0, 0},

    {0x36, {0xC8}, 1, 0, 0},                                 /* MADCTL: MY+MX, RGB */

    /* positive / negative gamma */
    {0xE0, {0x12, 0x1C, 0x10, 0x18, 0x33, 0x2C, 0x25, 0x28,
            0x28, 0x27, 0x2F, 0x3C, 0x00, 0x03, 0x03, 0x10}, 16, 2, 0},
    {0xE1, {0x12, 0x1C, 0x10, 0x18, 0x2D, 0x28, 0x23, 0x28,
            0x28, 0x26, 0x2F, 0x3B, 0x00, 0x03, 0x03, 0x10}, 16, 2, 0},

    {0x3A, {0x05}, 1, 0, 0},                                 /* 16bpp RGB565 */
    {0x29, {}, 0, 0, 0},                                     /* display on */
};

static const SPI_LCD_PANEL_DESC lcd_panel = {
    .name = "ST7735S",
    .width = ST7735S_LCD_WIDTH,
    .height = ST7735S_LCD_HEIGHT,
    .left_offset = ST7735S_LEFT_OFFSET,
    .top_offset = ST7735S_TOP_OFFSET,
    .rgb = 1,
    .freq_div = SPI_LCD_FREQ_DIV_CR8_DEFAULT,        /* 20MHz */
    .init_seq = st7735s_init_seq,
    .init_seq_len = sizeof(st7735s_init_seq) / sizeof(st7735s_init_seq[0]),
};

#elif LCD_PANEL_TYPE == LCD_PANEL_JM
/* JM LCD */
static const SPI_LCD_INIT_CMD jm_init_seq[] = {
    {0xFE, {}, 0, 0, 0},
    {0xEF, {}, 0, 0, 0},
    {0xB3, {0x03}, 1, 0, 0},
    {0xB6, {0x11}, 1, 0, 0},
    {0xA3, {0x11}, 1, 0, 0},
    {0xAC, {0x0B}, 1, 0, 0},

    {0x21, {}, 0, 0, 0},                                     /* inversion on */

    {0x36, {0xC0}, 1, 0, 0},                                 /* MX,MY,RGB; mirror: 0x80 0xC0 0xE0 */

    {0x3A, {0x05}, 1, 0, 0},
    {0xB4, {0x21}, 1, 0, 0},

    {0xF0, {0x08, 0x5F, 0x2D, 0x6D, 0xBF, 0x37, 0x36, 0x00,
            0x07, 0x10, 0x17, 0x15, 0x0F}, 13, 2, 0},        /* gamma */

    {0xF1, {0x05, 0x22, 0x24, 0x31, 0xAB, 0x00, 0x01, 0x00,
            0x02, 0x16, 0x19, 0x16, 0x15, 0x0F}, 14, 2, 0},

    {0xFE, {}, 0, 0, 0},
    {0xFF, {}, 0, 0, 0},
    {0x35, {0x00}, 1, 0, 0},
    {0x44, {0x00}, 1, 0, 0},
    {0x11, {}, 0, 0, 120},                                   /* sleep out */
    {0x29, {}, 0, 0, 0},                                     /* display on */
    {0x2C, {}, 0, 0, 0},                                     /* write RAM */
};

static const SPI_LCD_PANEL_DESC lcd_panel = {
    .name = "JM",
    .width = 128,
    .height = 160,
    .left_offset = 0,
    .top_offset = 0,
    .rgb = 1,
    .freq_div = 4,          /* 83.25MHz */
    .init_seq = jm_init_seq,
    .init_seq_len = sizeof(jm_init_seq) / sizeof(jm_init_seq[0]),
};

#elif LCD_PANEL_TYPE == LCD_PANEL_NV3023B
/* NV3023B */
static const SPI_LCD_INIT_CMD nv3023b_init_seq[] = {
    {0x11, {}, 0, 0, 120},                                   /* sleep out */

    {0xFF, {0xA5}, 1, 0, 0},                                 /* enable test mode */
    {0x3E, {0x08}, 1, 0, 0},
    {0x3A, {0x65}, 1, 0, 0},                                 /* pixel format */

    /* power and timing control */
    {0x82, {0x00}, 1, 0, 0},
    {0x98, {0x00}, 1, 0, 0},
    {0x63, {0x0F}, 1, 0, 0},
    {0x64, {0x0F}, 1, 0, 0},
    {0xB4, {0x34}, 1, 0, 0},
    {0xB5, {0x30}, 1, 0, 0},
    {0x83, {0x03}, 1, 0, 0},
    {0x86, {0x04}, 1, 0, 0},
    {0x87, {0x16}, 1, 0, 0},
    {0x88, {0x28}, 1, 0, 0},
    {0x89, {0x2F}, 1, 0, 0},
    {0x93, {0x63}, 1, 0, 0},
    {0x96, {0x81}, 1, 0, 0},
    {0xC3, {0x11}, 1, 0, 0},
    {0xE6, {0x00}, 1, 0, 0},
    {0x99, {0x01}, 1, 0, 0},
    {0x44, {0x00}, 1, 0, 0},

    /* positive gamma: 0x70~0x7F, one parameter per register */
    {0x70, {0x02, 0x0E, 0x0A, 0x12, 0x19, 0x1D, 0x46, 0x0B,
            0x0E, 0x3D, 0x05, 0x07, 0x12, 0x0B, 0x0B, 0x08}, 16, 1, 0},

    /* negative gamma: 0xA0~0xAF, one parameter per register */
    {0xA0, {0x1E, 0x3F, 0x0A, 0x0D, 0x08, 0x23, 0x3D, 0x04,
            0x09, 0x30, 0x0A, 0x0E, 0x0E, 0x07, 0x2D, 0x10}, 16, 1, 0},

    {0xFF, {0x00}, 1, 0, 0},                                 /* exit test mode */
    {0x11, {}, 0, 0, 200},                                   /* sleep out */
    {0x36, {0x08}, 1, 0, 0},                                 /* MADCTL */
    {0x29, {}, 0, 0, 200},                                   /* display on */
};

static const SPI_LCD_PANEL_DESC lcd_panel = {
    .name = "NV3023B",
    .width = 128,
    .height = 128,
    .left_offset = 0,
    .top_offset = 0,
    .rgb = 1,
    .freq_div = 4,          /* 83.25MHz */
    .init_seq = nv3023b_init_seq,
    .init_seq_len = sizeof(nv3023b_init_seq) / sizeof(nv3023b_init_seq[0]),
};

#else
#error "Unsupported LCD_PANEL_TYPE"
#endif

const SPI_LCD_PANEL_DESC *lcd_get_panel(void)
{
    return &lcd_panel;
}

static const SPI_LCD_PANEL_DESC *g_lcd_panel;

static const SPI_LCD_PANEL_DESC *spi_lcd_panel_get(void)
{
    if (g_lcd_panel == NULL)
    {
        g_lcd_panel = lcd_get_panel();
    }
    return g_lcd_panel;
}

static void spi_lcd_exec_init_seq(SPI_LCD_DEF_PTR dev,
                                  const SPI_LCD_INIT_CMD *seq,
                                  uint32_t seq_len)
{
    uint8_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;
    uint32_t i, j;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    for (i = 0; i < seq_len; i++)
    {
        const SPI_LCD_INIT_CMD *cmd = &seq[i];

        switch (cmd->seq_type)
        {
        case 1:
            for (j = 0; j < cmd->len; j++)
            {
                Write(Command, cmd->cmd + j);
                Write(Parameter, cmd->data[j]);
            }
            break;
        case 2:
            Write(Command, cmd->cmd);
            for (j = 0; j < cmd->len; j++)
            {
                Write(Parameter, cmd->data[j]);
            }
            break;
        case 0:
        default:
            Write(Command, cmd->cmd);
            for (j = 0; j < cmd->len; j++)
            {
                Write(Parameter, cmd->data[j]);
            }
            break;
        }

        if (cmd->delay_ms > 0)
        {
            usleep(cmd->delay_ms * 1000u);
        }
    }
}

static uint16_t spi_lcd_swap_rb(uint16_t pixel)
{
    return (uint16_t)(((pixel & 0x001F) << 11) | (pixel & 0x07E0) | ((pixel & 0xF800) >> 11));
}

static void spi_lcd_set_window(SPI_LCD_DEF_PTR dev,
                               const SPI_LCD_PANEL_DESC *panel,
                               uint16_t x_start, uint16_t y_start,
                               uint16_t x_end, uint16_t y_end)
{
    uint8_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;
    uint16_t x1 = x_start + panel->left_offset;
    uint16_t y1 = y_start + panel->top_offset;
    uint16_t x2 = x_end + panel->left_offset;
    uint16_t y2 = y_end + panel->top_offset;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    /* column address set */
    Write(Command, 0x2a);
    Write(Parameter, x1 >> 8);
    Write(Parameter, x1 & 0xff);
    Write(Parameter, x2 >> 8);
    Write(Parameter, x2 & 0xff);

    /* row address set */
    Write(Command, 0x2b);
    Write(Parameter, y1 >> 8);
    Write(Parameter, y1 & 0xff);
    Write(Parameter, y2 >> 8);
    Write(Parameter, y2 & 0xff);
}

int32_t spi_lcd_show_color(SPI_LCD_DEF_PTR dev, uint16_t color, uint8_t x_start, uint8_t y_start, uint8_t x_end, uint8_t y_end)
{
    uint8_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;
    const SPI_LCD_PANEL_DESC *panel = spi_lcd_panel_get();

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    /* BGR panel: swap R and B channels */
    if (panel->rgb == 0)
    {
        color = spi_lcd_swap_rb(color);
    }

    spi_lcd_set_window(dev, panel, x_start, y_start, x_end, y_end);

    Write(Command , 0x2C);
    for(int i = 0; i < dev->width; i++)
    {
        for(int j = 0; j < dev->height; j++)
        {
            Write(Parameter, color >> 8);
            Write(Parameter, color & 0xff);
        }
    }

    io_printf("spi_lcd_show_color: 0x%X, width: %d, height: %d\n", color, dev->width, dev->height);

    return E_OK;
}

void spi_lcd_show_image(SPI_LCD_DEF_PTR dev, const uint8_t * pic)
{
    uint8_t local_buf[1];
    uint8_t picH;
    uint8_t picL;
    const SPI_LCD_PANEL_DESC *panel = spi_lcd_panel_get();
    DEV_SPI_TRANSFER cmd_xfer;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    spi_lcd_show_color(dev, 0xffff, 0, 0, dev->width - 1, dev->height - 1); // CLEAR

    spi_lcd_set_window(dev, panel, 0, 0, dev->width - 1, dev->height - 1);

    Write(Command , 0x2C);

    for(int i = 0; i < dev->width * dev->height; i++)
    {
        uint16_t pixel;

        picL = *(pic+i*2);
        picH = *(pic+i*2+1);
        pixel = (uint16_t)((picH << 8) | picL);

        /* BGR panel: swap R and B channels */
        if (panel->rgb == 0)
        {
            pixel = spi_lcd_swap_rb(pixel);
        }

        Write(Parameter, pixel >> 8);
        Write(Parameter, pixel & 0xff);
    }

}

uint32_t spi_lcd_get_id(SPI_LCD_DEF_PTR dev)
{
    uint32_t id = 0;
    uint8_t local_buf[4] = {0};
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] = RDID1; // RDDID

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, local_buf, 1, 2);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer, Command) == 0) {
        id = (local_buf[0] << 16) | (local_buf[1] << 8) | local_buf[2];
    } else {
        id = -1;
    }

    return id;
}

SPI_LCD_DEF(lcd, QSPI_SHARE, 0, 0, 0);
static struct spi_desc lcd_spi_desc;
static struct spi_init_param lcd_spi_param = {
    .device_id = QSPI_SHARE,
    .max_speed_hz = 0,
    .chip_select = 0,
    .mode = SPI_MODE_0,
};

static uint8_t lcd_inited;

int lcd_init(void)
{
    const SPI_LCD_PANEL_DESC *panel = lcd_get_panel();
    int32_t ret = 0;

    if (lcd_inited != 0)
    {
        return 0;
    }

    /* Panel-specific resolution and SPI clock */
    lcd->width = panel->width;
    lcd->height = panel->height;
    lcd_spi_param.max_speed_hz = panel->freq_div;

    ret = spi_lcd_hw_init(lcd, &lcd_spi_desc, &lcd_spi_param);
    if (ret != 0)
    {
        io_printf("lcd_init failed, err %d\n", ret);
        return (int)ret;
    }

    spi_lcd_backlight(0);
    spi_lcd_reset();

    usleep(120000);
    spi_lcd_exec_init_seq(lcd, panel->init_seq, panel->init_seq_len);
    usleep(120000);
    spi_lcd_show_color(lcd, BLACK, 0, 0, lcd->width - 1, lcd->height - 1);
    /* The display owner enables the backlight after the first frame. */

    lcd_inited = 1;

    io_printf("LCD init success (%s, %ux%u)\n", panel->name, panel->width, panel->height);

#if 0
    static uint8_t color_buf[GC9106_LCD_WIDTH * GC9106_LCD_HEIGHT * 2];

    spi_lcd_show_color(lcd, RED, 0, 0, lcd->width - 1, lcd->height - 1);
    usleep(200000);

    spi_lcd_show_color(lcd, GREEN, 0, 0, lcd->width - 1, lcd->height - 1);
    usleep(200000);
    spi_lcd_show_color(lcd, BLUE, 0, 0, lcd->width - 1, lcd->height - 1);
    usleep(200000);
    spi_lcd_show_color(lcd, YELLOW, 0, 0, lcd->width - 1, lcd->height - 1);
    usleep(200000);
    spi_lcd_show_color(lcd, WHITE, 0, 0, lcd->width - 1, lcd->height - 1);
    usleep(100000);

    uint16_t color_bar[] = {
        RED, GREEN, BLUE, YELLOW, PURPLE, CYAN, WHITE, BLACK,
        RED, GREEN, BLUE, YELLOW, PURPLE, CYAN, WHITE, BLACK,
    };
    uint32_t index = 0;
    uint32_t color_count = sizeof(color_bar) / sizeof(color_bar[0]);
    uint32_t cols_per_color = lcd->width / color_count;
    for (int row = 0; row < lcd->height; row++)
    {
        for (int color = 0; color < color_count; color++)
        {
            for (int col = 0; col < cols_per_color; col++)
            {
                /* show_image expects little-endian pixels (low byte first) */
                color_buf[index++] = color_bar[color] & 0xFF;
                color_buf[index++] = color_bar[color] >> 8;
            }
        }
    }

    spi_lcd_show_image(lcd, color_buf);

    spi_lcd_backlight(1);
    io_printf("LCD bare test: color bars held on screen\n");
#endif
    return 0;
}

void lcd_fill_color(uint16_t color)
{
    spi_lcd_show_color(lcd, color, 0, 0, lcd->width - 1, lcd->height - 1);
    usleep(200000);
}

static uint8_t lcd_sleeping;

int lcd_set_display_enabled(uint8_t enabled)
{
    return lcd_inited ? spi_lcd_display(lcd, enabled != 0U) : -1;
}

int lcd_set_sleep(uint8_t enabled)
{
    int ret;

    if (!lcd_inited)
    {
        return -1;
    }
    ret = spi_lcd_sleep(lcd, enabled ? 1U : 0U);
    if (ret == 0)
    {
        lcd_sleeping = (enabled == 0U);
        usleep(120000U);
    }
    return ret;
}

int lcd_screen_off(void)
{
    int ret;

    if (!lcd_inited)
    {
        return -1;
    }

    spi_lcd_backlight(0U);
    ret = lcd_set_display_enabled(0U);
    if (ret != 0)
    {
        return ret;
    }
    if (!lcd_sleeping)
    {
        ret = lcd_set_sleep(0U);
        if (ret != 0)
        {
            return ret;
        }
    }
    return 0;
}

int lcd_screen_on(void)
{
    int ret;

    if (!lcd_inited)
    {
        return -1;
    }

    if (lcd_sleeping)
    {
        ret = lcd_set_sleep(1U);
        if (ret != 0)
        {
            return ret;
        }
    }
    ret = lcd_set_display_enabled(1U);
    if (ret != 0)
    {
        return ret;
    }
    spi_lcd_backlight(1U);
    return 0;
}

int lcd_flush(const SPI_LCD_AREA *area,
                 const void *pixel_data,
                 uint32_t pixel_count)
{
    const SPI_LCD_PANEL_DESC *panel = spi_lcd_panel_get();
    SPI_LCD_DEF_PTR dev = lcd;
    const uint16_t *pixel;
    uint8_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;
    uint32_t i;

    if ((area == NULL) || (pixel_data == NULL))
    {
        return -1;
    }

    /* area must be a valid rectangle inside the panel */
    if ((area->x1 > area->x2) || (area->y1 > area->y2) ||
        (area->x2 >= lcd->width) || (area->y2 >= lcd->height))
    {
        return -1;
    }

    /* pixel_count must match the rectangle: (x2-x1+1) * (y2-y1+1) */
    if (pixel_count != (uint32_t)(area->x2 - area->x1 + 1) * (uint32_t)(area->y2 - area->y1 + 1))
    {
        return -1;
    }

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    /* column/row address set for the target area (offsets added inside) */
    spi_lcd_set_window(lcd, panel, area->x1, area->y1, area->x2, area->y2);

    /* pixel data: RGB565, row-major, little-endian in memory; MSB first on SPI */
    Write(Command, 0x2C);
    pixel = (const uint16_t *)pixel_data;
    for (i = 0; i < pixel_count; i++)
    {
        uint16_t px = *pixel++;

        /* BGR panel: swap R and B channels */
        if (panel->rgb == 0)
        {
            px = spi_lcd_swap_rb(px);
        }

        Write(Parameter, px >> 8);
        Write(Parameter, px & 0xff);
    }

    return 0;
}

int lcd_get_resolution(SPI_LCD_RESOLUTION *resolution)
{
    const SPI_LCD_PANEL_DESC *panel = lcd_get_panel();

    if(resolution != NULL) {
        resolution->width = panel->width;
        resolution->height = panel->height;
    }
    return 0;
}
