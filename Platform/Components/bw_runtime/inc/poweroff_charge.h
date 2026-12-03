/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : poweroff_charge.h
Description : Charging control while the system is powered off.
History:
***************************************************************************/

#ifndef POWEROFF_CHARGE_H
#define POWEROFF_CHARGE_H

#include "FreeRTOS.h"

int poweroff_charge_should_enter(void);
BaseType_t poweroff_charge_start(void);
void poweroff_charge_request_normal_boot(void);
int lowbatt_boot_gate_should_block(void);
void lowbatt_boot_gate_block(void);

#endif /* POWEROFF_CHARGE_H */
