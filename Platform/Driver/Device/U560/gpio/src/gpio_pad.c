/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : gpio_pad.c
Description : GPIO pad configuration and pin access.
History:
***************************************************************************/

#include "basic_io.h"
#include "armv7_system.h"
#include "gpio_pad.h"


uint32_t gpio_value_get(uint32_t pin)
{
	return io_in32(U560_GPIO_BASE + 0x4U * pin);
}

/*****************************************************************************
 * @brief GPIO drv strength set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. drv_str -  drv strength
 *
 * @return reg value.
*******************************************************************************/
void gpio_drvstr_set(uint32_t pin, uint32_t drv_str)
{
	uint32_t tmp;
	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));

	tmp &= 0xffff0fffU;
	tmp |= drv_str<<12;

	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);

}


/*****************************************************************************
 * @brief GPIO mode set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. mode -  gpio mode
 *      3. pdpu -  pull up  or down
 *      4. slew_rate -  slew rate config to slow or high 
 *
 * @return None.
*******************************************************************************/
void gpio_mode_set(uint32_t pin, uint32_t mode, uint32_t pdpu, uint32_t slew_rate)
{
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;
	
	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));
	pinreg->pdpu = pdpu;
	pinreg->sl = slew_rate;

	switch(mode)
	{
		case GPIO_MODE_INPUT:
			pinreg->ie = 1;
			pinreg->oen = 1;
			break;
		case GPIO_MODE_OUTPUT:
			pinreg->oen = 0;
			pinreg->ie = 0;
			break;
		case GPIO_MODE_AF:
			pinreg->ie = 1;
			pinreg->oen = 0;
			break;
		case GPIO_MODE_ANALOG:
			break;
		default:
			break;

	}

	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);

}


/*****************************************************************************
 * @brief GPIO  gpio_af_set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. alt_func_num -  select gpio function , 0 (GPIO) 
 *
 * @return None.
*******************************************************************************/
void gpio_af_set(uint32_t pin, uint32_t alt_func_num)
{
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;

	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));

    pinreg->func_sel = alt_func_num;

	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);
}


/*****************************************************************************
 * @brief GPIO write pin value
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. data -  gpio write output value
 *
 * @return None.
*******************************************************************************/
void gpio_write(uint32_t pin, uint32_t data)
{
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;

	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));
	pinreg->pout = data;
	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);
}


/*****************************************************************************
 * @brief GPIO read pin value
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. *data -  read gpio value
 *
 * @return None.
*******************************************************************************/
void gpio_read(uint32_t pin, uint32_t *data)
{
	uint32_t tmp;
	
	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 * pin));
	*data = tmp>>31;
}

static gpio_irq_data_t s_gpio_irq_data[GPIO_PIN_MAX];

//=========================================================GPIO_CONTROLLER FUNC =============================================

void gpio_ctrl_write(uint32_t pin, uint32_t level)
{

	uint32_t bank;
	uint32_t value;
	uint32_t pin_number;

	bank = pin / 16;
	pin_number = pin % 16;
	value = ((u32)1 << (pin_number + 16U)) | (level << pin_number);
	
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_DR + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
}

uint32_t gpio_ctrl_read(uint32_t pin)
{
	uint32_t bank,reg_val;
	uint32_t pin_number;

	bank = pin / 32;
	pin_number = pin % 32;

	reg_val = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_EXT_PORT + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE));

	return ((reg_val >> pin_number) & 0x1);
}

void gpio_ctrl_direction_set(uint32_t pin, uint32_t direction)
{
	uint32_t bank;
	uint32_t pin_number;
	uint32_t value;

	bank = pin / 16;
	pin_number = pin % 16;

	/*oen - 1 out 0 in ; ien - 0 out 1 in*/
	if (direction == GPIO_CTRL_DIRECTION_INPUT)
	{
		value = ((u32)1 << (pin_number + 16U));	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_DDR_OE + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
		value = ((u32)1 << (pin_number + 16U)) | ((u32)1 << pin_number);	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_DDR_IE + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);

	}
	else
	{
		value = ((u32)1 << (pin_number + 16U));	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_DDR_IE + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
		value = ((u32)1 << (pin_number + 16U)) | ((u32)1 << pin_number);	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_DDR_OE + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);

	}
}


void gpio_ctrl_intr_disable(uint32_t pin)
{

	uint32_t bank;
	uint32_t pin_number;
	uint32_t value;

	bank = pin / 4;
	pin_number = pin % 4;

	value = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_INTR_CTRL + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE));
	value = (value & ~(1U << (pin_number * 4U))) | (1U << (pin_number + 16U));
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_INTR_CTRL + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
}

void gpio_ctrl_intr_enable(uint32_t pin ,uint32_t intr_type)
{

	uint32_t bank;
	uint32_t pin_number;
	uint32_t value,tmp;

	bank = pin / 4;
	pin_number = pin % 4;

	tmp = ((intr_type << 1) | 0x1) << (pin_number * 4);

	value = ((u32)1 << (pin_number + 16U)) | tmp;	
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_INTR_CTRL + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
}



void gpio_ctrl_intr_clear(uint32_t pin)
{
	uint32_t bank;
	uint32_t pin_number;
	uint32_t value;

	bank = pin / 32;
	pin_number = pin % 32;

	value = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_INTR_CLR + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE));
	value = value | ( (u32)1 << pin_number);
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_INTR_CLR + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
}

uint32_t gpio_ctrl_intr_status_get(uint32_t pin)
{

	uint32_t bank;
	uint32_t pin_number;
	uint32_t value;

	bank = pin / 32;
	pin_number = pin % 32;

	value = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_INTR_RAW + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE));

	return ((value >> pin_number) & 0x1);
}

void gpio_ctrl_debounce_enable(uint32_t pin)
{
	uint32_t bank;
	uint32_t pin_number;
	uint32_t value;

	bank = pin / 16;
	pin_number = pin % 16;

	value = ((u32)1 << (pin_number + 16U)) | ((u32)0x1 << pin_number);	
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_CTRL_REG_DEBOUNCE + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) , value);
}

static inline uint32_t gpio_ctrl_bank_intr_status_get(uint32_t bank)
{
	return io_in32(U560_GPIO_CONTROLLER_BASE +  GPIO_CTRL_REG_INTR_STATUS_CPU0 + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE));

}

static inline void gpio_ctrl_bank_intr_clear(uint32_t bank, uint32_t intr_status)
{
	io_out32(U560_GPIO_CONTROLLER_BASE +  GPIO_CTRL_REG_INTR_CLR + ((u32)(bank) * GPIO_CTRL_BANK_STRIDE) ,intr_status);
}

uint32_t gpio_ctrl_irq_register(uint32_t gpio_num,gpio_irq_callback_t callback, void *private_data)
{
	if (gpio_num < 0 || gpio_num >= GPIO_PIN_MAX)
	{
		return 1;
	}
	
	for (int i=0;i<GPIO_PIN_MAX;i++)
	{
		if (i == gpio_num)
		{
			s_gpio_irq_data[i].callback = callback;
			s_gpio_irq_data[i].irq_num = gpio_num;
			s_gpio_irq_data[i].private_data = private_data;
			s_gpio_irq_data[i].registered = 1;
			
			return 0;
		}
	}
	
	return 1;
}


uint32_t gpio_ctrl_irq_unregister(uint32_t gpio_num)
{

	if (gpio_num < 0 || gpio_num >= GPIO_PIN_MAX)
	{
		return 1;
	}

	for (int i=0;i<GPIO_PIN_MAX;i++)
	{
		if ((s_gpio_irq_data[i].irq_num == gpio_num) && (s_gpio_irq_data[i].registered))
		{
			s_gpio_irq_data[i].callback=NULL;
			s_gpio_irq_data[i].registered = 0;
			s_gpio_irq_data[i].private_data = NULL;

			return 0;
		}
	}

	return 1;
}


void gpio_ctrl_irq_handler(void)
{
	uint32_t bank,intr_status,pin;
	
	gpio_irq_data_t * irq_data;

	for (bank = 0U; bank < 6; bank++) 
	{
		intr_status = gpio_ctrl_bank_intr_status_get(bank);
		if (intr_status  != (u32)0) 
		{
			gpio_ctrl_bank_intr_clear(bank,intr_status);
			for (int i=0; i<32; i++)
			{
				if ((intr_status >> i) & 0x1)
				{
					pin = bank * 32 + i;
					if( pin >= GPIO_PIN_MAX )
					{
						break;
					}

					irq_data = &s_gpio_irq_data[pin];
					if (irq_data->registered)
					{
						irq_data->callback(irq_data->irq_num,irq_data->private_data);

					}
				}
			}
		}
	}
}