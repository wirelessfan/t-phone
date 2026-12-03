/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : net_config.h
Description : NAT and firewall configuration persistence.
History:
***************************************************************************/

#ifndef NET_CONFIG_H
#define NET_CONFIG_H

#include "nat_firewall.h"

int net_config_nat_save(void);
int net_config_nat_load(void);
int net_config_firewall_validate(const nat_firewall_config_t *config);
/* The caller must hold the lwIP core lock. */
int net_config_firewall_validate_nolock(const nat_firewall_config_t *config);
/* Schedules persistence outside the lwIP core thread. */
int net_config_firewall_save_async(int reload_nat);
int net_config_firewall_load(void);

#endif
