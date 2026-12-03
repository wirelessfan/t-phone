/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : board_init.c
Description : Reference board hardware initialization.
History:
***************************************************************************/

#include "t4mod_product.h"

#include "board_config.h"
#include "gpio.h"
#include "u560_mod.h"

void t4mod_product_board_init(void)
{
    t4mod_product_gpio_init();
}

#if U560_ENABLE_NETWORK_LED_SAMPLE
void t4mod_product_init_network_leds( void )
{
    ( void ) u560_gpio_write( U560_BOARD_LED_GREEN_GPIO, 0 );
    ( void ) u560_gpio_config( U560_BOARD_LED_GREEN_GPIO, 1 );
    ( void ) u560_gpio_write( U560_BOARD_LED_RED_GPIO, 1 );
    ( void ) u560_gpio_config( U560_BOARD_LED_RED_GPIO, 1 );
}
#endif
