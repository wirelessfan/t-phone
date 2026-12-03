/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : spi.h
Description : U560 SPI bus access.
History:
***************************************************************************/

#ifndef SPI_H_
#define SPI_H_

/******************************************************************************/
/***************************** Include Files **********************************/
/******************************************************************************/

#include <stdint.h>
#include <stdlib.h>

/******************************************************************************/
/********************** Macros and Constants Definitions *********************/
/******************************************************************************/

#define SPI_CPHA    0x01
#define SPI_CPOL    0x02

/* Return codes used by low-level SPI transfer functions */
#ifndef SUCCESS
#define SUCCESS     (0)
#endif
#ifndef FAILURE
#define FAILURE     (-1)
#endif

#ifndef EINVAL
#define EINVAL      22
#endif

/******************************************************************************/
/*************************** Types Declarations *******************************/
/******************************************************************************/

typedef enum spi_mode {
    SPI_MODE_0 = (0 | 0),
    SPI_MODE_1 = (0 | SPI_CPHA),
    SPI_MODE_2 = (SPI_CPOL | 0),
    SPI_MODE_3 = (SPI_CPOL | SPI_CPHA)
} spi_mode;

typedef enum spi_bit_order {
    /** Most-significant bit (MSB) first */
    SPI_BIT_ORDER_MSB_FIRST = 0,
    /** Least-significant bit (LSB) first */
    SPI_BIT_ORDER_LSB_FIRST = 1,
} spi_bit_order;

/* Forward declaration for use in spi_platform_ops */
struct spi_desc;
struct spi_init_param;
struct spi_msg;


/* Optional platform-specific operation vtable */
struct spi_platform_ops {
    /** SPI initialization function pointer */
    int32_t (*init)(struct spi_desc *, const struct spi_init_param *);
    /** SPI write/read function pointer */
    int32_t (*write_and_read)(struct spi_desc *, uint8_t *, uint16_t);
    /** Iterate over the spi_msg array and send all messages at once */
    int32_t (*transfer)(struct spi_desc *, struct spi_msg *, uint32_t);
    /** SPI remove function pointer */
    int32_t (*remove)(struct spi_desc *);
};

/**
 * @struct spi_init_param
 * @brief  Structure holding the parameters for SPI initialization
 */
typedef struct spi_init_param {
    /** Device ID */
    uint32_t    device_id;
    /** maximum transfer speed */
    uint32_t    max_speed_hz;
    uint8_t     chip_select;
    spi_mode    mode;
    /** SPI bit order */
    spi_bit_order bit_order;
    const struct spi_platform_ops *platform_ops;
    void       *extra;
} spi_init_param;

typedef struct spi_desc {
    uint32_t    device_id;
    uint32_t    max_speed_hz;
    uint8_t     chip_select;
    spi_mode    mode;
    /** SPI bit order */
    spi_bit_order bit_order;
    const struct spi_platform_ops *platform_ops;
    void       *extra;
} spi_desc;

/******************************************************************************/
/************************ Functions Declarations ******************************/
/******************************************************************************/

#endif /* SPI_H_ */
