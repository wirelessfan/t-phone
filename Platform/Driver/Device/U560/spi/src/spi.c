/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : spi.c
Description : U560 SPI bus access.
History:
***************************************************************************/

/***************************************************************************//**
 *   @file   spi.c
 *   @brief  SPI HAL wrapper — delegates to platform_ops vtable.
 *
 *   Reference implementation based on Analog Devices no-OS spi.c.
 ******************************************************************************/

#include <inttypes.h>
#include "spi.h"
#include <stdlib.h>
#include "basic_state.h"

