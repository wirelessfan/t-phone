/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : platform_config.h
Description : U560 platform configuration for peripheral drivers.
History:
***************************************************************************/

/* platform_config.h - U560 platform-specific configuration */
#ifndef _PLATFORM_CONFIG_H_
#define _PLATFORM_CONFIG_H_

/*
 * Most SPI platform constants (CHIP_SPI_x_BASE, PAD_QSPI_*, CHIP_QSPI2_XIP_EN,
 * QSPI_FLASH_CLK_CTRL, QSPI_CLK_*) are already defined in dw_spi_dev.h and
 * dw_clk.h, which are included by the SPI driver sources.
 * This header exists to satisfy the shared include directive; project-level
 * overrides can be added here if needed.
 */

#ifndef INLINE
#define INLINE __inline__
#endif

#ifndef ENABLE_U560_SD
#define ENABLE_U560_SD 0
#endif

#ifndef USB_NOCACHE_RAM_SECTION
#define USB_NOCACHE_RAM_SECTION __attribute__((section(".usb_uncached")))
#endif

#ifndef USB_NOCACHE_RAM_SETUP_PING_SECTION
#define USB_NOCACHE_RAM_SETUP_PING_SECTION __attribute__((section(".usb_uncached")))
#endif

#ifndef USB_NOCACHE_RAM_SETUP_PONG_SECTION
#define USB_NOCACHE_RAM_SETUP_PONG_SECTION __attribute__((section(".usb_uncached")))
#endif

#ifndef USB_NOCACHE_HIBERNATION_SECTION
#define USB_NOCACHE_HIBERNATION_SECTION __attribute__((section(".usb_uncached")))
#endif

#ifndef ALIGNMENT_CACHELINE
#define ALIGNMENT_CACHELINE __attribute__((aligned(64)))
#endif

#endif /* _PLATFORM_CONFIG_H_ */
