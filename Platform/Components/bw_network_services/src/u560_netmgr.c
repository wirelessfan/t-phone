/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_netmgr.c
Description : Network interface registration and default route selection.
History:
***************************************************************************/

#include "u560_netmgr.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"

#define U560_NETMGR_MAX_INTERFACES      6U
#define U560_NETMGR_ALIAS_LEN           16U

typedef struct
{
    struct netif *netif;
    u560_netif_kind_t kind;
    u560_netif_role_t role;
    char alias[U560_NETMGR_ALIAS_LEN];
    uint8_t in_use;
} u560_netif_entry_t;

static u560_netif_entry_t g_u560_netif_entries[U560_NETMGR_MAX_INTERFACES];

static int u560_netmgr_is_operational(struct netif *netif);

static u560_netif_entry_t *u560_netmgr_find_entry(struct netif *netif)
{
    uint32_t i;

    if (netif == NULL)
    {
        return NULL;
    }

    for (i = 0U; i < U560_NETMGR_MAX_INTERFACES; i++)
    {
        if ((g_u560_netif_entries[i].in_use != 0U) &&
            (g_u560_netif_entries[i].netif == netif))
        {
            return &g_u560_netif_entries[i];
        }
    }

    return NULL;
}

static const u560_netif_entry_t *u560_netmgr_find_const_entry(const struct netif *netif)
{
    return u560_netmgr_find_entry((struct netif *)netif);
}

static int u560_netmgr_alias_conflicts(const char *alias, const struct netif *exclude)
{
    uint32_t i;

    if ((alias == NULL) || (alias[0] == '\0'))
    {
        return 0;
    }

    for (i = 0U; i < U560_NETMGR_MAX_INTERFACES; i++)
    {
        if ((g_u560_netif_entries[i].in_use != 0U) &&
            (g_u560_netif_entries[i].netif != exclude) &&
            (strcmp(g_u560_netif_entries[i].alias, alias) == 0))
        {
            return 1;
        }
    }

    return 0;
}

struct netif *u560_netmgr_next_netif(unsigned int *cursor)
{
    while ((cursor != NULL) && (*cursor < U560_NETMGR_MAX_INTERFACES))
    {
        const u560_netif_entry_t *entry = &g_u560_netif_entries[*cursor];
        (*cursor)++;
        if ((entry->in_use != 0U) && (entry->netif != NULL))
        {
            return entry->netif;
        }
    }
    return NULL;
}

static struct netif *u560_netmgr_first_registered_netif_by_role(u560_netif_role_t role, int require_operational)
{
    uint32_t i;

    for (i = 0U; i < U560_NETMGR_MAX_INTERFACES; i++)
    {
        if ((g_u560_netif_entries[i].in_use == 0U) ||
            (g_u560_netif_entries[i].netif == NULL) ||
            (g_u560_netif_entries[i].role != role))
        {
            continue;
        }

        if ((require_operational == 0) || (u560_netmgr_is_operational(g_u560_netif_entries[i].netif) != 0))
        {
            return g_u560_netif_entries[i].netif;
        }
    }

    return NULL;
}

static int u560_netmgr_is_operational(struct netif *netif)
{
    int is_operational = 0;

    if (netif == NULL)
    {
        return 0;
    }

    LOCK_TCPIP_CORE();
    is_operational = (netif_is_up(netif) && netif_is_link_up(netif) &&
                      !ip4_addr_isany_val(*netif_ip4_addr(netif))) ? 1 : 0;
    UNLOCK_TCPIP_CORE();

    return is_operational;
}

static struct netif *u560_netmgr_pick_default_candidate(void)
{
    struct netif *netif;
    unsigned int cursor = 0U;

    netif = u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_WAN, 1);
    if (netif != NULL)
    {
        return netif;
    }

    netif = u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_LAN, 1);
    if (netif != NULL)
    {
        return netif;
    }

    netif = u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_WAN, 0);
    if (netif != NULL)
    {
        return netif;
    }

    netif = u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_LAN, 0);
    if (netif != NULL)
    {
        return netif;
    }

    return u560_netmgr_next_netif(&cursor);
}

static void u560_netmgr_refresh_default_netif(void)
{
    struct netif *candidate;

    candidate = u560_netmgr_pick_default_candidate();
    if (candidate != NULL)
    {
        (void)u560_netmgr_set_default_netif(candidate);
    }
}

int u560_netmgr_register_netif_ex(struct netif *netif,
                                  u560_netif_kind_t kind,
                                  const char *alias,
                                  u560_netif_role_t role,
                                  int make_default)
{
    u560_netif_entry_t *entry;
    uint32_t i;

    if (netif == NULL)
    {
        return -1;
    }

    if (u560_netmgr_alias_conflicts(alias, netif) != 0)
    {
        return -2;
    }

    entry = u560_netmgr_find_entry(netif);
    if (entry == NULL)
    {
        for (i = 0U; i < U560_NETMGR_MAX_INTERFACES; i++)
        {
            if (g_u560_netif_entries[i].in_use == 0U)
            {
                entry = &g_u560_netif_entries[i];
                memset(entry, 0, sizeof(*entry));
                entry->in_use = 1U;
                entry->netif = netif;
                break;
            }
        }
    }

    if (entry == NULL)
    {
        return -3;
    }

    entry->kind = kind;
    entry->role = role;
    if (alias != NULL)
    {
        strncpy(entry->alias, alias, sizeof(entry->alias) - 1U);
        entry->alias[sizeof(entry->alias) - 1U] = '\0';
    }
    else
    {
        entry->alias[0] = '\0';
    }

    if (make_default != 0)
    {
        return u560_netmgr_set_default_netif(netif);
    }

    u560_netmgr_refresh_default_netif();
    return 0;
}

int u560_netmgr_register_netif(struct netif *netif,
                               u560_netif_kind_t kind,
                               const char *alias,
                               int make_default)
{
    return u560_netmgr_register_netif_ex(netif,
                                         kind,
                                         alias,
                                         U560_NETIF_ROLE_UNKNOWN,
                                         make_default);
}

int u560_netmgr_set_default_netif(struct netif *netif)
{
    if (netif == NULL)
    {
        return -1;
    }

    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
    {
        netif_set_default(netif);
        return 0;
    }

    LOCK_TCPIP_CORE();
    netif_set_default(netif);
    UNLOCK_TCPIP_CORE();
    return 0;
}

struct netif *u560_netmgr_get_default_netif(void)
{
    struct netif *netif;

    LOCK_TCPIP_CORE();
    netif = netif_default;
    UNLOCK_TCPIP_CORE();

    if (netif != NULL)
    {
        return netif;
    }

    return u560_netmgr_pick_default_candidate();
}

struct netif *u560_netmgr_get_wan_netif(void)
{
    struct netif *netif;

    netif = u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_WAN, 1);
    if (netif != NULL)
    {
        return netif;
    }

    return u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_WAN, 0);
}

struct netif *u560_netmgr_get_lan_netif(void)
{
    struct netif *netif;

    netif = u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_LAN, 1);
    if (netif != NULL)
    {
        return netif;
    }

    return u560_netmgr_first_registered_netif_by_role(U560_NETIF_ROLE_LAN, 0);
}

struct netif *u560_netmgr_find_netif(const char *name)
{
    struct netif *netif = NULL;
    uint32_t i;

    if ((name == NULL) || (name[0] == '\0'))
    {
        return NULL;
    }

    LOCK_TCPIP_CORE();
    if (strcmp(name, "default") == 0)
    {
        netif = netif_default;
    }
    else
    {
        netif = netif_find(name);
    }
    UNLOCK_TCPIP_CORE();

    if (netif != NULL)
    {
        return netif;
    }

    for (i = 0U; i < U560_NETMGR_MAX_INTERFACES; i++)
    {
        if ((g_u560_netif_entries[i].in_use != 0U) &&
            (strcmp(g_u560_netif_entries[i].alias, name) == 0))
        {
            return g_u560_netif_entries[i].netif;
        }
    }

    return NULL;
}

u560_netif_kind_t u560_netmgr_get_netif_kind(const struct netif *netif)
{
    const u560_netif_entry_t *entry = u560_netmgr_find_const_entry(netif);

    if (entry == NULL)
    {
        return U560_NETIF_KIND_UNKNOWN;
    }

    return entry->kind;
}

u560_netif_role_t u560_netmgr_get_netif_role(const struct netif *netif)
{
    const u560_netif_entry_t *entry = u560_netmgr_find_const_entry(netif);

    if (entry == NULL)
    {
        return U560_NETIF_ROLE_UNKNOWN;
    }

    return entry->role;
}

const char *u560_netmgr_get_netif_alias(const struct netif *netif)
{
    const u560_netif_entry_t *entry = u560_netmgr_find_const_entry(netif);

    if (entry == NULL)
    {
        return NULL;
    }

    return entry->alias;
}
