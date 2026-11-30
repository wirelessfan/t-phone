#include "u560_client_traffic.h"
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "lwip/sys.h"
#include "lwip/timeouts.h"

#define CLIENT_STATS_ACTIVE 0x100U

typedef struct
{
    u560_client_traffic_snapshot_t snapshot;
    uint64_t tokens[2]; /* Byte-milliseconds. */
    uint32_t capacity[2]; /* Bytes; precomputed outside the packet path. */
    uint32_t updated[2];
    uint32_t generation[2];
} client_traffic_entry_t;

static client_traffic_entry_t xClients[U560_CLIENT_TRAFFIC_MAX];
static struct
{
    uint8_t mac[6];
    uint8_t slot; /* Zero caches a miss; otherwise the table index plus one. */
} xCache[32];
static uint32_t ulGeneration, ulNextSlot;
volatile uint32_t u560_client_traffic_active;

static void prvStopWatching(void *arg)
{
    (void)arg;
    taskENTER_CRITICAL();
    u560_client_traffic_active &= ~CLIENT_STATS_ACTIVE;
    taskEXIT_CRITICAL();
}

/* CGI and timeout callbacks run in the TCP/IP thread. */
void u560_client_traffic_watch(void)
{
    sys_untimeout(prvStopWatching, NULL);
    sys_timeout(6000U, prvStopWatching, NULL);
    taskENTER_CRITICAL();
    u560_client_traffic_active |= CLIENT_STATS_ACTIVE;
    taskEXIT_CRITICAL();
}

static int prvMacValid(const uint8_t mac[6])
{
    static const uint8_t zero[6] = { 0 };
    return (mac != NULL) && ((mac[0] & 1U) == 0U) && (memcmp(mac, zero, 6U) != 0);
}

static uint32_t prvCapacity(uint32_t rate)
{
    uint64_t bytes = (uint64_t)rate * 1024U / 10U;
    return (rate == U560_CLIENT_RATE_UNLIMITED) ? 0U : (uint32_t)((bytes < 1514U) ? 1514U : bytes);
}

static int prvLimited(const client_traffic_entry_t *entry)
{
    return (entry->generation[0] != 0U) &&
           ((entry->snapshot.limit_kbps[0] != U560_CLIENT_RATE_UNLIMITED) ||
            (entry->snapshot.limit_kbps[1] != U560_CLIENT_RATE_UNLIMITED));
}

/* Caller holds the lock. Only control-plane requests may recycle slots. */
static client_traffic_entry_t *prvFind(const uint8_t mac[6], int create)
{
    uint32_t hash = mac[5] & 31U;
    client_traffic_entry_t *entry = NULL;
    uint32_t i;
    if ((!create || xCache[hash].slot) && memcmp(xCache[hash].mac, mac, 6U) == 0)
        return xCache[hash].slot ? &xClients[xCache[hash].slot - 1U] : NULL;
    for (i = 0U; i < U560_CLIENT_TRAFFIC_MAX; i++)
        if (xClients[i].generation[0] && memcmp(xClients[i].snapshot.mac, mac, 6U) == 0) break;
    if (i < U560_CLIENT_TRAFFIC_MAX) entry = &xClients[i];
    else if (create)
    {
        for (i = 0U; i < U560_CLIENT_TRAFFIC_MAX; i++)
        {
            entry = &xClients[ulNextSlot++ % U560_CLIENT_TRAFFIC_MAX];
            if (!prvLimited(entry)) break;
        }
        if (i == U560_CLIENT_TRAFFIC_MAX) return NULL;
        memset(entry, 0, sizeof(*entry));
        memcpy(entry->snapshot.mac, mac, 6U);
        entry->snapshot.limit_kbps[0] = entry->snapshot.limit_kbps[1] = U560_CLIENT_RATE_UNLIMITED;
        if (++ulGeneration == 0U) ++ulGeneration;
        entry->generation[0] = entry->generation[1] = ulGeneration;
        memset(xCache, 0, sizeof(xCache)); /* Invalidate recycled slot references. */
    }
    memcpy(xCache[hash].mac, mac, 6U);
    xCache[hash].slot = entry ? (uint8_t)(entry - xClients + 1U) : 0U;
    return entry;
}

/* NULL rates query/register a visible client; otherwise update both directions. */
int u560_client_traffic_configure(const uint8_t mac[6], const uint32_t rates[2],
                                  u560_client_traffic_snapshot_t *previous)
{
    client_traffic_entry_t *entry;
    int limited = rates && ((rates[0] != U560_CLIENT_RATE_UNLIMITED) ||
                            (rates[1] != U560_CLIENT_RATE_UNLIMITED));
    int result = -1;
    uint32_t i;
    if (previous != NULL)
    {
        memset(previous, 0, sizeof(*previous));
        previous->limit_kbps[0] = previous->limit_kbps[1] = U560_CLIENT_RATE_UNLIMITED;
    }
    if (!prvMacValid(mac)) return -1;
    for (i = 0U; rates && (i < 2U); i++)
        if (rates[i] > U560_CLIENT_RATE_MAX_KBPS && rates[i] != U560_CLIENT_RATE_UNLIMITED) return -1;
    taskENTER_CRITICAL();
    entry = prvFind(mac, rates ? (limited && (u560_client_traffic_active & ~CLIENT_STATS_ACTIVE) < U560_CLIENT_LIMIT_MAX) :
                                ((u560_client_traffic_active & CLIENT_STATS_ACTIVE) != 0U));
    if (limited && ((entry == NULL) || (!prvLimited(entry) &&
        ((u560_client_traffic_active & ~CLIENT_STATS_ACTIVE) >= U560_CLIENT_LIMIT_MAX)))) goto done;
    if (previous && entry) *previous = entry->snapshot;
    if (rates && entry)
    {
        u560_client_traffic_active += limited - prvLimited(entry);
        for (i = 0U; i < 2U; i++)
        {
            if (entry->snapshot.limit_kbps[i] == rates[i]) continue;
            entry->snapshot.limit_kbps[i] = rates[i];
            entry->capacity[i] = prvCapacity(rates[i]);
            entry->tokens[i] = (uint64_t)entry->capacity[i] * 1000U;
            entry->updated[i] = sys_now();
            if (++ulGeneration == 0U) ++ulGeneration;
            entry->generation[i] = ulGeneration;
        }
    }
    result = 0;
done:
    taskEXIT_CRITICAL();
    return result;
}

int u560_client_traffic_begin(const uint8_t mac[6], uint8_t direction, uint32_t length,
                              u560_client_traffic_ticket_t *ticket)
{
    client_traffic_entry_t *entry;
    uint32_t rate;
    int allowed = 1;
    if (ticket == NULL) return 0;
    ticket->generation = 0U;
    if (u560_client_traffic_active == 0U) return 1;
    if ((mac == NULL) || (direction > U560_CLIENT_DOWN) || (length == 0U) || (length > 65549U)) return 0;
    taskENTER_CRITICAL();
    entry = prvFind(mac, 0);
    if (entry == NULL) goto done;
    rate = entry->snapshot.limit_kbps[direction];
    if (rate == U560_CLIENT_RATE_UNLIMITED && !(u560_client_traffic_active & CLIENT_STATS_ACTIVE)) goto done;
    if (rate == 0U) allowed = 0;
    else if (rate != U560_CLIENT_RATE_UNLIMITED)
    {
        uint32_t now = sys_now();
        uint64_t capacity = (uint64_t)entry->capacity[direction] * 1000U;
        uint64_t cost = (uint64_t)length * 1000U;
        entry->tokens[direction] += (uint64_t)(now - entry->updated[direction]) * rate * 1024U;
        entry->updated[direction] = now;
        if (entry->tokens[direction] > capacity) entry->tokens[direction] = capacity;
        allowed = entry->tokens[direction] >= cost;
        if (!allowed) goto done;
        entry->tokens[direction] -= cost;
    }
    if (!allowed) goto done;
    ticket->slot = (uint8_t)(entry - xClients);
    ticket->generation = entry->generation[direction];
    ticket->direction = direction;
    ticket->length = length;
    ticket->collect = (u560_client_traffic_active & CLIENT_STATS_ACTIVE) != 0U;
    ticket->refund = rate != U560_CLIENT_RATE_UNLIMITED;
done:
    taskEXIT_CRITICAL();
    return allowed;
}

void u560_client_traffic_complete(u560_client_traffic_ticket_t *ticket, int sent)
{
    client_traffic_entry_t *entry;
    uint8_t direction;
    if ((ticket == NULL) || (ticket->generation == 0U) ||
        (ticket->slot >= U560_CLIENT_TRAFFIC_MAX) || (ticket->direction > U560_CLIENT_DOWN)) return;
    direction = ticket->direction;
    taskENTER_CRITICAL();
    entry = &xClients[ticket->slot];
    if (entry->generation[direction] == ticket->generation)
    {
        if (sent && ticket->collect && (u560_client_traffic_active & CLIENT_STATS_ACTIVE))
            entry->snapshot.bytes[direction] += ticket->length;
        if (!sent && ticket->refund && (entry->snapshot.limit_kbps[direction] <= U560_CLIENT_RATE_MAX_KBPS))
        {
            uint64_t capacity = (uint64_t)entry->capacity[direction] * 1000U;
            entry->tokens[direction] += (uint64_t)ticket->length * 1000U;
            if (entry->tokens[direction] > capacity) entry->tokens[direction] = capacity;
        }
    }
    ticket->generation = 0U;
    taskEXIT_CRITICAL();
}
