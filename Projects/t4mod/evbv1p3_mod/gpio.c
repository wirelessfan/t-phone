/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : gpio.c
Description : Reference board GPIO initialization.
History:
***************************************************************************/

#include "gpio.h"
#include "gpio_pad.h"

void t4mod_product_gpio_init(void)
{
    /* Board GPIO setup is intentionally isolated here for future pinmux work. */

    gpio_mode_set(CHARGE_EN_GPIO, GPIO_MODE_AF, GPIO_NO_PDPU, GPIO_LOW_SLEW_RATE);
    gpio_output_options_set(CHARGE_EN_GPIO, GPIO_OTYPE_PP);
    gpio_af_set(CHARGE_EN_GPIO, GPIO_PAD_0);
    gpio_write(CHARGE_EN_GPIO, 0u);

}
