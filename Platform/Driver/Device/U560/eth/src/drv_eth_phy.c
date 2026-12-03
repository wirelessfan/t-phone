/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : drv_eth_phy.c
Description : Ethernet PHY control and initialization.
History:
***************************************************************************/

#include "dw_eth.h"
#include "drv_eth_phy.h"
#include "basic_io.h"
#include "gpio_pad.h"

#define ETH_TIME_OUT                 10000000
#define PHY_REG_WR_MAX_RETRY         100
#define U560_ETH_INIT_LOG_LIMIT      30U

#define GPIO_PAD_ETH_PHY_RESET_T2    61

#if (CONFIG_CPTOP_VERSION==0x1)
#define GPIO_PAD_ETH_PHY_RESET       60
#define ETH_PER1_CTRL_REG            0x630c0090
#define ETH_PWR_CTRL_REG             U560_GPIO_BASE
#endif

#if (CONFIG_CPTOP_VERSION==0x2)
#if defined(U560_AP_MEMORY_LAYOUT_HYPERRAM) && (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
#define GPIO_PAD_ETH_PHY_RESET       72 // u560t4_MOD
#else
#define GPIO_PAD_ETH_PHY_RESET       55 // u560p1_EVB1P1
#endif

#define PAD_ETH_BOARD_PWR_ENABLE     74
#define ETH_PER1_CTRL_REG            0x630c0000
#define ETH_PWR_CTRL_REG             0x60100470
#endif

eth_phy_dev eth_phy;
static uint32_t s_eth_phy_init_attempt_count;

static int eth_phy_init_log_enabled(void)
{
    s_eth_phy_init_attempt_count++;
    if (s_eth_phy_init_attempt_count <= U560_ETH_INIT_LOG_LIMIT)
    {
        return 1;
    }

    if (s_eth_phy_init_attempt_count == (U560_ETH_INIT_LOG_LIMIT + 1U))
    {
        io_printf("[Ethernet] PHY init logs suppressed after %u retries\r\n",
                  (unsigned)U560_ETH_INIT_LOG_LIMIT);
    }
    return 0;
}

static inline void delay(uint32_t count)
{
    while(count--)
    {
        asm volatile("");
    }
}

void eth_phy_set_speed_mode(uint32_t mode)
{
    // io_out32((UINTPTR)ETH_PER1_CTRL_REG , ETH_PER1_CTRL_RESET_100M_TX_DELAY);  // rst eth   100M
    // io_out32((UINTPTR)ETH_PER1_CTRL_REG , ETH_PER1_CTRL_RESET_1000M_TX_DELAY); // rst eth   1000M

    // io_out32((UINTPTR)ETH_PER1_CTRL_REG , ETH_PER1_CTRL_RESET_100M_TX_NO_DELAY);      // rst eth   100M  TX no Delay
    // io_out32((UINTPTR)ETH_PER1_CTRL_REG , ETH_PER1_CTRL_RESET_1000M_TX_NO_DELAY);        // rst eth   1000M TX no Delay

    io_out32((UINTPTR)ETH_PER1_CTRL_REG , mode);
}

void eth_phy_set_power()
{
    uint32_t temp = 0;

    temp = io_in32((uint32_t)(ETH_PWR_CTRL_REG));
#if (CONFIG_CPTOP_VERSION==0x1)
    temp |= 1<<3;
#elif (CONFIG_CPTOP_VERSION==0x2)
    temp |= 3<<7;
#endif
    io_out32((UINTPTR)ETH_PWR_CTRL_REG, temp); //config eth 1.8V
}

int32_t phy_write_reg(uint8_t phy_addr, uint8_t reg_addr, uint16_t reg_value)
{
    uint32_t temp;
    uint32_t retry = PHY_REG_WR_MAX_RETRY;

    /* Take care not to alter MDC clock configuration */
    temp = ETH->MACMDIOAR & ETH_MACMDIOAR_CR;
    /* Set up a write operation */
    temp |= ETH_MACMDIOAR_GOC_Val(1) | ETH_MACMDIOAR_GB;
    /* PHY address */
    temp |= (phy_addr << 21) & ETH_MACMDIOAR_PA;
    /* Register address */
    temp |= (reg_addr << 16) & ETH_MACMDIOAR_RDA;

    /* Data to be written in the PHY register */
    ETH->MACMDIODR = reg_value & ETH_MACMDIODR_GD;

    /* Start a write operation */
    ETH->MACMDIOAR = temp;
    /* Wait for the write to complete */
    while(((ETH->MACMDIOAR & ETH_MACMDIOAR_GB) > 0) && retry--)
    {
        usleep(100);
    }

    if(retry < 0)
    {
        io_printf("PHY write reg %02x timeout!", reg_addr);
        return E_TMOUT;
    }

    return E_OK;
}

int32_t phy_read_reg(uint8_t phy_addr, uint8_t reg_addr)
{
    uint16_t reg_value = 0;
    uint32_t status = 0;
    uint32_t retry = PHY_REG_WR_MAX_RETRY;

    /* Take care not to alter MDC clock configuration */
    status = ETH->MACMDIOAR & ETH_MACMDIOAR_CR;
    /* Set up a read operation */
    status |= ETH_MACMDIOAR_GOC_Val(3) | ETH_MACMDIOAR_GB;
    /* PHY address */
    status |= (phy_addr << 21) & ETH_MACMDIOAR_PA;
    /* Register address */
    status |= (reg_addr << 16) & ETH_MACMDIOAR_RDA;

    /* Start a read operation */
    ETH->MACMDIOAR = status;
    /* Wait for the read to complete */
    while(((ETH->MACMDIOAR & ETH_MACMDIOAR_GB) > 0) && retry--)
    {
        usleep(100);
    }

    if(retry < 0)
    {
        io_printf("PHY read reg %02x timeout!", reg_addr);
        return E_TMOUT;
    }

    /* Get register value */
    reg_value = ETH->MACMDIODR & ETH_MACMDIODR_GD;

    return reg_value;
}

int32_t eth_phy_init_afterwakeup(void)
{
    uint32_t temp = 0;

    if(!(eth_phy.reset_pin == GPIO_PAD_ETH_PHY_RESET_T2 || eth_phy.reset_pin == GPIO_PAD_ETH_PHY_RESET))
    {
        io_printf("eth phy wake up init fail\n");
        return -1;
    }

    gpio_af_set(eth_phy.reset_pin, GPIO_PAD_0);
    gpio_write(eth_phy.reset_pin, 1);

    // io_out32((UINTPTR)ETH_PER1_CTRL_REG , ETH_PER1_CTRL_RESET_1000M_TX_NO_DELAY);        // rst eth   1000M TX no Delay
    eth_phy_set_speed_mode(ETH_PER1_CTRL_RESET_1000M_TX_NO_DELAY);

#if (CONFIG_CPTOP_VERSION==0x1)
    eth_phy_set_power();
#endif

    temp = ETH->MACMDIOAR;
    temp |= 1<<10;
    ETH->MACMDIOAR = temp;

    return E_OK;
}

int32_t eth_phy_init(uint32_t wait_time)
{
    uint32_t status = 0xDEADBEEF;
    volatile uint32_t tickstart = 0;
    uint32_t temp = 0;
    int log_enabled;

    log_enabled = eth_phy_init_log_enabled();

    eth_phy.reset_pin = GPIO_PAD_ETH_PHY_RESET;

#if defined(U560_AP_MEMORY_LAYOUT_HYPERRAM) && (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
    gpio_mode_set(PAD_ETH_BOARD_PWR_ENABLE, GPIO_MODE_OUTPUT, GPIO_NO_PDPU, GPIO_HIGH_SLEW_RATE);
    gpio_af_set(PAD_ETH_BOARD_PWR_ENABLE, GPIO_PAD_0);
    gpio_write(PAD_ETH_BOARD_PWR_ENABLE, 1);
#endif

    /** set output signal, input signal*/
    gpio_af_set(eth_phy.reset_pin, GPIO_PAD_0);
    gpio_mode_set(eth_phy.reset_pin, GPIO_MODE_OUTPUT, GPIO_NO_PDPU, GPIO_HIGH_SLEW_RATE);

    gpio_write(eth_phy.reset_pin, 1);
    usleep(10000);  // at least 10ms
    /** GPIO output 0*/
    gpio_write(eth_phy.reset_pin, 0);
    usleep(10000);  // at least 10ms
    /** GPIO output 1*/
    gpio_write(eth_phy.reset_pin, 1);

    eth_phy_set_speed_mode(ETH_PER1_CTRL_RESET_1000M_TX_NO_DELAY);

#if (CONFIG_CPTOP_VERSION==0x1)
    eth_phy_set_power();
#endif

    /** Useless in FPGA*/
    // io_out32((UINTPTR)0x6010c1a0, 0x45180); // rxd0 No PDPU 
    // io_out32((UINTPTR)0x6010c1a4, 0x45180); // rxd1 No PDPU

    temp = ETH->MACMDIOAR;
    temp |= 1<<10;
    ETH->MACMDIOAR = temp;

    /* PHY needs wait at least 72ms tp read the reg after the PHY reset done.*/
    usleep(80000);

    uint16_t oui_msb = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYID1);
    uint16_t oui_lsb = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYID2);

    eth_phy.phy_chip_id = oui_msb << 16 | oui_lsb;
    if (log_enabled)
    {
        io_printf("[Ethernet] RTL8211F ID is 0x%X\n", eth_phy.phy_chip_id);
    }
    
    /** set ref clk 25M*/
    status = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYCR2);
    temp = status & ~RTL8211F_PHYCR2_CLKOUT_FREQ_SEL;
    phy_write_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYCR2, temp);

    /* Soft Reset PHY transceiver, remove later */
    phy_write_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR, RTL8211F_BMCR_RESET);
    /* Wait for the PHY clock to recover after software reset. */
    usleep(80000);
    status = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR);

    /* Wait for the reset to complete */
    usleep(100);
    tickstart = GTime_getLow32();
    while (status & RTL8211F_BMCR_RESET)
    {
        status = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR);
        usleep(100);

        /* judge timeout */
        if((GTime_getLow32() - tickstart) > ETH_TIME_OUT)
        {
            if (log_enabled)
            {
                io_printf("\r\n[Ethernet] RTL8211F init fail\n");
            }
            return E_TMOUT;
        }
    }

    /** Disable auto-negotiation */
    status = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_BMSR);

    if(ETH_INFINIT == wait_time)
    {
        if (log_enabled)
        {
            io_printf("[Ethernet] Auto negotiation, RTL8211F is linking...\n");
        }
        while (!(status & RTL8211F_BMSR_LINK_STATUS))
        {
            status = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_BMSR);
            usleep(1000);
        }
        if (log_enabled)
        {
            io_printf("[Ethernet] RTL8211F linked\r\n");
        }
    }
    else
    {
        /** set phy 100M and Duplex, it's useless under auto-negotiation mode*/
        // temp = status & ~RTL8211F_BMCR_SPEED_SEL_MSB | RTL8211F_BMCR_SPEED_SEL_LSB | RTL8211F_BMCR_DUPLEX_MODE;
        // phy_write_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR, temp);
    }

    /* The PHY will generate interrupts when link status changes are detected */
    phy_write_reg(RTL8211F_PHY_ADDR, RTL8211F_INER, RTL8211F_INER_LINK_STATUS);

    eth_phy.phy_bmsr = status;
    eth_phy.phy_bmcr = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR);
    eth_phy.phy_cr2  = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYCR2);
    eth_phy.phy_sr   = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYSR);
    s_eth_phy_init_attempt_count = 0U;
    if (log_enabled)
    {
        io_printf("[Ethernet] RTL8211F BMCR: 0x%x, BMSR: 0x%x, PHYCR2: 0x%x, PHYSR: 0x%x\r\n", eth_phy.phy_bmcr, eth_phy.phy_bmsr, eth_phy.phy_cr2, eth_phy.phy_sr);
    }

    return E_OK;
}
