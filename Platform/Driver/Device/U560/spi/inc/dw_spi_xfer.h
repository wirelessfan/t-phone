/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_spi_xfer.h
Description : DesignWare SPI transfer handling.
History:
***************************************************************************/

#ifndef __DW_SPI_XFER_H__
#define __DW_SPI_XFER_H__

/******************************************************************************/
/***************************** Include Files **********************************/
/******************************************************************************/
#include "spi.h"
#include "basic_types.h"


/******************************************************************************/
/********************** Macros and Constants Definitions **********************/
/******************************************************************************/


/******************************************************************************/
/*************************** Types Declarations *******************************/
/******************************************************************************/

/**
 * @struct dw_spi_extra_desc
 * @brief dw specific SPI extra descriptor
 */
typedef struct dw_spi_desc {
	/** SPI flags */
	uint32_t		flags;
	/** SPI configuration */
	void			*config;
	/** SPI instance */
	void			*instance;

} dw_spi_desc;


/******************************************************************************/
/************************ Functions Declarations ******************************/
/******************************************************************************/

/* Initialize the SPI communication peripheral. */
int32_t dw_spi_init(struct spi_desc *desc, const struct spi_init_param *param);

/* Free the resources allocated by spi_init(). */
int32_t dw_spi_remove(struct spi_desc *desc);

/** Set QSPI pimux reg, change to SPI mode */
void qspi_pad_cfg(uint32_t id, uint32_t func);

/* Restore QSPI flash pads and clock after low-power entry. */
void spi_init_after_wakeup(void);

#endif
