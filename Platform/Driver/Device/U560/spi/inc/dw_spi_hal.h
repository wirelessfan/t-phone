/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_spi_hal.h
Description : DesignWare SPI hardware abstraction definitions.
History:
***************************************************************************/

/* ------------------------------------------
 * Copyright (c) 2017, Synopsys, Inc. All rights reserved.

 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:

 * 1) Redistributions of source code must retain the above copyright notice, this
 * list of conditions and the following disclaimer.

 * 2) Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation and/or
 * other materials provided with the distribution.

 * 3) Neither the name of the Synopsys, Inc., nor the names of its contributors may
 * be used to endorse or promote products derived from this software without
 * specific prior written permission.

 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
   --------------------------------------------- */

#ifndef _DEVICE_DW_SPI_HAL_H_
#define _DEVICE_DW_SPI_HAL_H_

/* DW APB SPI bit definitions */

/**
 * DesignWare SPI hal ctrl0 macros,
 * include dfs, scph, scppl, tmod, etc
 */
#define DW_SPI_CTRLR0_DFS_MASK                  (0x1f)

#define DW_SPI_CTRLR0_SC_OFS                    (8)
#define DW_SPI_CTRLR0_SC_MASK                   (0x300)
// #define DW_SPI_CTRLR0_SCPH_HIGH                 (0x40)
// #define DW_SPI_CTRLR0_SCPH_LOW                  (0)
// #define DW_SPI_CTRLR0_SCPOL_HIGH                (0x80)
// #define DW_SPI_CTRLR0_SCPOL_LOW                 (0)

#define DW_SPI_CTRLR0_TMOD_MASK                 (0x300)
#define DW_SPI_TMOD_TRANSMIT_RECEIVE            (0x0 << 10)
#define DW_SPI_TMOD_TRANSMIT_ONLY               (0x1 << 10)
#define DW_SPI_TMOD_RECEIVE_ONLY                (0x2 << 10)
#define DW_SPI_TMOD_EEPROM_READ_ONLY            (0x3 << 10)

#define DW_SPI_CTRLR0_FRF_MOTOROLA              (0x0  << 6)
#define DW_SPI_CTRLR0_FRF_TI                    (0x1 << 6)
#define DW_SPI_CTRLR0_FRF_MICROWIRE             (0x2 << 6)

#define DW_SPI_CTRLR0_SLV_OE_DISABLE            (1 << 12)
#define DW_SPI_CTRLR0_SLV_OE_ENABLE             (0 << 12)

/**
 * DesignWare SPI hal Interrupt Status Flags
 */
#define DW_SPI_TX_OVERFLOW_ERROR                (0x2)
#define DW_SPI_RX_UNDERFLOW_ERROR               (0x4)
#define DW_SPI_RX_OVERFLOW_ERROR                (0x8)

#define DW_SPI_ISR_RX_FIFO_INT_MASK             (0x10)
#define DW_SPI_ISR_TX_FIFO_INT_MASK             (0x1)
#define DW_SPI_ISR_TX_OVERFLOW_INT_MASK         (0x2)
#define DW_SPI_ISR_RX_UNDERFLOW_INT_MASK        (0x4)
#define DW_SPI_ISR_RX_OVERFLOW_INT_MASK         (0x8)

/**
 * DesignWare SPI hal Status Flags
 */
#define DW_SPI_SR_DCOL                          (0x40)
#define DW_SPI_SR_TXE                           (0x20)
#define DW_SPI_SR_RFF                           (0x10)
#define DW_SPI_SR_RFNE                          (0x8)
#define DW_SPI_SR_TFE                           (0x4)
#define DW_SPI_SR_TFNF                          (0x2)
#define DW_SPI_SR_BUSY                          (0x1)

/**
 * DesignWare SPI hal ssi enable macros
 */
/* Macros */
#define DW_SPI_SSI_ENABLE                       (1)     /*!< SSI Enable */
#define DW_SPI_SSI_DISABLE                      (0)     /*!< SSI Disable */

/**
 * DesignWare SPI hal interrupt mask macros
 */
#define DW_SPI_IMR_MSTIM                        (0x20)  /*!< Multi-Master Contention Interrupt Mask */
#define DW_SPI_IMR_RXFIM                        (0x10)  /*!< Receive FIFO Full Interrupt Mask */
#define DW_SPI_IMR_RXOIM                        (0x08)  /*!< Receive FIFO Overflow Interrupt Mask */
#define DW_SPI_IMR_RXUIM                        (0x04)  /*!< Receive FIFO Underflow Interrupt Mask */
#define DW_SPI_IMR_TXOIM                        (0x02)  /*!< Transmit FIFO Overflow Interrupt Mask */
#define DW_SPI_IMR_TXEIM                        (0x01)  /*!< Transmit FIFO Empty Interrupt Mask */
#define DW_SPI_IMR_DMADONEIM                    (0x800)

#define DW_SPI_IMR_XFER                         (DW_SPI_IMR_TXEIM | DW_SPI_IMR_RXFIM | DW_SPI_IMR_TXOIM | DW_SPI_IMR_RXOIM | DW_SPI_IMR_RXUIM)

#define DW_SPI_SSI_IDLE                         (1)
#define DW_SPI_SPI_TRANSMIT                     (1)
#define DW_SPI_SPI_RECEIVE                      (2)
#define DW_SPI_SSI_MASTER                       (1 << 31)
#define DW_SPI_SSI_SLAVE                        (0 << 31)

#define DW_SPI_LOOPBACK_TEST                    (1 << 13)

#ifndef DW_SPI_CALC_FIFO_LEN_ENABLE
#define DW_SPI_CALC_FIFO_LEN_ENABLE             (1)     /*!< Defaultly enable calculate fifo length */
#endif

#ifndef DW_SPI_MAX_FIFO_LENGTH
#define DW_SPI_MAX_FIFO_LENGTH                  (256)   /*!< Max FIFO depth for designware SPI device */
#endif

#ifndef DW_SPI_MIN_FIFO_LENGTH
#define DW_SPI_MIN_FIFO_LENGTH                  (2)     /*!< Min FIFO depth for designware SPI device */
#endif

#endif /* _DEVICE_DW_SPI_HAL_H_ */
