/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mod_network_config.h
Description : Default network configuration for the module.
History:
***************************************************************************/

#ifndef MOD_NETWORK_CONFIG_H
#define MOD_NETWORK_CONFIG_H

#define MOD_CFG_DIR "/config"
#define MOD_LAN_OCTET0                 192u
#define MOD_LAN_OCTET1                 168u
#define MOD_LAN_SUBNET_MIN             0u
#define MOD_LAN_SUBNET_MAX             255u
#define MOD_LAN_HOST_ADDR              1u
#define MOD_DHCP_DEFAULT_SUBNET        100u
#define MOD_DHCP_DEFAULT_START_HOST    100u
#define MOD_DHCP_DEFAULT_END_HOST      200u
#define MOD_LAN_MASK_OCTET0            255u
#define MOD_LAN_MASK_OCTET1            255u
#define MOD_LAN_MASK_OCTET2            255u
#define MOD_LAN_MASK_OCTET3            0u

#define MOD_DEFAULT_LAN_MASK           "255.255.255.0"

#define MOD_DEFAULT_DNS1               "223.5.5.5"
#define MOD_DEFAULT_DNS1_OCTET0        223u
#define MOD_DEFAULT_DNS1_OCTET1        5u
#define MOD_DEFAULT_DNS1_OCTET2        5u
#define MOD_DEFAULT_DNS1_OCTET3        5u
#define MOD_DEFAULT_DNS2               "114.114.114.114"
#define MOD_DEFAULT_DNS2_OCTET0        114u
#define MOD_DEFAULT_DNS2_OCTET1        114u
#define MOD_DEFAULT_DNS2_OCTET2        114u
#define MOD_DEFAULT_DNS2_OCTET3        114u

#define DHCP_DEFAULT_LEASE_SECONDS    86400UL

#endif
