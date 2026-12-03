/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_netmgr.h
Description : Network interface registration and default route selection.
History:
***************************************************************************/

#ifndef U560_NETMGR_H
#define U560_NETMGR_H

struct netif;

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    U560_NETIF_KIND_UNKNOWN = 0,
    U560_NETIF_KIND_5GNET,
    U560_NETIF_KIND_BR_LAN,
    U560_NETIF_KIND_ETHERNET,
    U560_NETIF_KIND_WIFI,
    U560_NETIF_KIND_USB_RNDIS
} u560_netif_kind_t;

typedef enum
{
    U560_NETIF_ROLE_UNKNOWN = 0,
    U560_NETIF_ROLE_WAN,
    U560_NETIF_ROLE_LAN
} u560_netif_role_t;

int u560_netmgr_register_netif(struct netif *netif,
                               u560_netif_kind_t kind,
                               const char *alias,
                               int make_default);
int u560_netmgr_register_netif_ex(struct netif *netif,
                                  u560_netif_kind_t kind,
                                  const char *alias,
                                  u560_netif_role_t role,
                                  int make_default);
int u560_netmgr_set_default_netif(struct netif *netif);
struct netif *u560_netmgr_get_default_netif(void);
struct netif *u560_netmgr_get_wan_netif(void);
struct netif *u560_netmgr_get_lan_netif(void);
/* Start with a zero cursor to visit registered interfaces in registration order. */
struct netif *u560_netmgr_next_netif(unsigned int *cursor);
struct netif *u560_netmgr_find_netif(const char *name);
u560_netif_kind_t u560_netmgr_get_netif_kind(const struct netif *netif);
u560_netif_role_t u560_netmgr_get_netif_role(const struct netif *netif);
const char *u560_netmgr_get_netif_alias(const struct netif *netif);
/* Also declared in cli_app.h for CLI integrations. */
void u560_netmgr_register_cli(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_NETMGR_H */
