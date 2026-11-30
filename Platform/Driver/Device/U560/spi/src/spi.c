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

