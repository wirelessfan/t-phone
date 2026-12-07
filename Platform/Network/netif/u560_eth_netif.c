/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_eth_netif.c
Description : U560 Ethernet interface for lwIP.
History:
***************************************************************************/

#include "u560_eth_netif.h"
#include "u560_netif.h"
#include "dhcp_server.h"
#include "mod_network_config.h"
#include "nand_lfs_port.h"
#include "lfs.h"
#include "u560_lwip_init.h"
#include "u560_netmgr.h"
#include "uni_netbuf.h"
#include "bsp_cache.h"
#include "bsp_gic.h"
#include "basic_io.h"
#include "dw_clk.h"
#include "dw_eth_qos.h"
#include "drv_eth_phy.h"
#include "gpio_pad.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "lwip/ip4_addr.h"
#include "lwip/ip6_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "netif/etharp.h"
#include "netif/ethernet.h"
#include "netif/bridgeif.h"
#if LWIP_IPV6
#include "lwip/ethip6.h"
#endif

#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>

#define U560_ETH_IRQ_ID RMGII_SBD_IRQn
#define U560_ETH_RX_POOL_COUNT 96u
#define U560_ETH_LINK_POLL_MS 500u
#define U560_ETH_REBIND_DOWN_MS 1500u
#define U560_ETH_TX_SEM_MAX_COUNT 64u
#define U560_ETH_TX_WAIT_MS 1000u
#define U560_ETH_INIT_LOG_LIMIT 30u

#ifndef CONFIG_ETH_POLLING_EN
#define CONFIG_ETH_POLLING_EN 0
#endif

struct netif g_eth_netif;

static ETH_HandleTypeDef s_eth_handle;
static TaskHandle_t s_eth_rx_task;
static TaskHandle_t s_eth_link_task_handle;
static SemaphoreHandle_t s_eth_tx_sem;
static uint8_t s_eth_mac[6];
static volatile int s_eth_link_up;

static ETH_DMADescTypeDef s_eth_tx_desc[ETH_TXBUFNB]
    __attribute__((aligned(64), section(".dma_uncached")));
static ETH_DMADescTypeDef s_eth_rx_desc[ETH_RXBUFNB]
    __attribute__((aligned(64), section(".dma_uncached")));
/* Both RX pool and TX buffers are in cacheable DDR:
 * - RX: DMA writes → invalidate cache lines before pbuf_take so CPU reads
 *   fresh data from DDR (filled by burst cacheline fills, far faster than NC).
 * - TX: CPU writes → clean (flush) cache lines before DMA starts so the DMA
 *   reads the freshly written data from DDR (CPU writes hit L1/L2 first,
 *   then a single bsp_dcache_clean_range drains them — far faster than NC
 *   writes which bypass the cache entirely and serialise on the memory bus).
 * DMA descriptors remain in .dma_uncached (small, descriptor-register writes
 * need to be immediately visible to hardware without cache maintenance). */
static uint8_t s_eth_rx_pool[U560_ETH_RX_POOL_COUNT][ETH_RX_BUF_SIZE]
    __attribute__((aligned(64)));   /* cacheable DDR; NOT .dma_uncached */
static uint32_t s_eth_rx_free[U560_ETH_RX_POOL_COUNT];
static uint32_t s_eth_rx_free_count;
static int s_u560_eth_link_logged = -1;
static uint32_t s_eth_hw_init_retry_count;

static uint8_t s_eth_tx_buf[ETH_TXBUFNB][ETH_TX_BUF_SIZE]
    __attribute__((aligned(64)));   /* cacheable DDR; NOT .dma_uncached */
static volatile uint32_t s_eth_tx_no_desc_count;
static volatile uint32_t s_eth_tx_submit_err_count;
static volatile uint32_t s_eth_tx_irq_err_count;
static uint8_t s_icmp6_rx_log_budget = 12U;
static uint8_t s_icmp6_tx_log_budget = 12U;

static const char *u560_icmp6_type_name(uint8_t type)
{
    switch (type) {
        case 133U:
            return "RS";
        case 134U:
            return "RA";
        case 135U:
            return "NS";
        case 136U:
            return "NA";
        default:
            return "ICMP6";
    }
}

static void u560_log_icmp6_frame_bytes(const char *dir,
                                       const uint8_t *frame,
                                       uint16_t length,
                                       uint8_t *budget)
{
    uint8_t nh;
    uint8_t type;
    uint16_t icmp_off;
    char src_ip[IP6ADDR_STRLEN_MAX];
    char dst_ip[IP6ADDR_STRLEN_MAX];
    ip6_addr_t src_addr;
    ip6_addr_t dst_addr;

    if ((frame == NULL) || (budget == NULL) || (*budget == 0U) || (length < 58U)) {
        return;
    }

    if ((((uint16_t)frame[12] << 8) | frame[13]) != 0x86DDU) {
        return;
    }

    if ((frame[14] >> 4) != 6U) {
        return;
    }

    nh = frame[20];
    if (nh != 58U) {
        return;
    }

    icmp_off = 54U;
    type = frame[icmp_off];
    if ((type != 133U) && (type != 134U) && (type != 135U) && (type != 136U)) {
        return;
    }

    memcpy((uint8_t *)&src_addr, frame + 22, 16U);
    memcpy((uint8_t *)&dst_addr, frame + 38, 16U);
    ip6_addr_clear_zone(&src_addr);
    ip6_addr_clear_zone(&dst_addr);
    ip6addr_ntoa_r(&src_addr, src_ip, sizeof(src_ip));
    ip6addr_ntoa_r(&dst_addr, dst_ip, sizeof(dst_ip));

#if 0
    io_printf("u560 eth %s %s len=%u plen=%u hlim=%u smac=%02X:%02X:%02X:%02X:%02X:%02X dmac=%02X:%02X:%02X:%02X:%02X:%02X src=%s dst=%s cksum=0x%02X%02X\r\n",
              dir,
              u560_icmp6_type_name(type),
              (unsigned)length,
              (unsigned)(((uint16_t)frame[18] << 8) | frame[19]),
              (unsigned)frame[21],
              (unsigned)frame[6], (unsigned)frame[7], (unsigned)frame[8],
              (unsigned)frame[9], (unsigned)frame[10], (unsigned)frame[11],
              (unsigned)frame[0], (unsigned)frame[1], (unsigned)frame[2],
              (unsigned)frame[3], (unsigned)frame[4], (unsigned)frame[5],
              src_ip, dst_ip,
              (unsigned)frame[icmp_off + 2U], (unsigned)frame[icmp_off + 3U]);

    if ((type == 134U) && (length >= 62U)) {
        io_printf("u560 eth %s RA flags=0x%02X router_lifetime=%u\r\n",
                  dir,
                  (unsigned)frame[icmp_off + 5U],
                  (unsigned)(((uint16_t)frame[icmp_off + 6U] << 8) | frame[icmp_off + 7U]));
    } else if ((type == 136U) && (length >= 58U)) {
        io_printf("u560 eth %s NA flags=0x%02X\r\n",
                  dir,
                  (unsigned)frame[icmp_off + 4U]);
    }
#endif

    (*budget)--;
}

static void u560_log_icmp6_pbuf_once(const char *dir, struct pbuf *p, uint8_t *budget)
{
    uint8_t frame[96];
    uint16_t copy_len;

    if ((p == NULL) || (budget == NULL) || (*budget == 0U)) {
        return;
    }

    copy_len = (p->tot_len < sizeof(frame)) ? p->tot_len : (uint16_t)sizeof(frame);
    if (pbuf_copy_partial(p, frame, copy_len, 0U) != copy_len) {
        return;
    }

    u560_log_icmp6_frame_bytes(dir, frame, copy_len, budget);
}

static void u560_eth_load_boot_addr(ip4_addr_t *ip, ip4_addr_t *mask, ip4_addr_t *gw)
{
    IP4_ADDR(ip, 192, 168, MOD_DHCP_DEFAULT_SUBNET, 1);
    IP4_ADDR(mask, 255, 255, 255, 0);
    *gw = *ip;
}

static inline uint32_t u560_eth_mmio_read(uint32_t addr)
{
    return *(volatile uint32_t *)addr;
}

static inline void u560_eth_mmio_write(uint32_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}

static void u560_eth_rx_pool_init(void)
{
    uint32_t index;

    s_eth_rx_free_count = U560_ETH_RX_POOL_COUNT;
    for (index = 0; index < U560_ETH_RX_POOL_COUNT; index++) {
        s_eth_rx_free[index] = U560_ETH_RX_POOL_COUNT - 1u - index;
    }
}

static uint8_t *u560_eth_rx_pool_acquire(void)
{
    uint32_t index;

    taskENTER_CRITICAL();
    if (s_eth_rx_free_count == 0u) {
        taskEXIT_CRITICAL();
        return NULL;
    }

    index = s_eth_rx_free[--s_eth_rx_free_count];
    taskEXIT_CRITICAL();
    return s_eth_rx_pool[index];
}

static void u560_eth_rx_pool_release(uint8_t *buffer)
{
    uintptr_t base;
    uintptr_t offset;
    uint32_t index;

    if (buffer == NULL) {
        return;
    }

    base = (uintptr_t)&s_eth_rx_pool[0][0];
    offset = (uintptr_t)buffer - base;
    if (offset >= sizeof(s_eth_rx_pool)) {
        return;
    }

    if ((offset % ETH_RX_BUF_SIZE) != 0u) {
        return;
    }

    index = (uint32_t)(offset / ETH_RX_BUF_SIZE);

    taskENTER_CRITICAL();
    if (s_eth_rx_free_count < U560_ETH_RX_POOL_COUNT) {
        s_eth_rx_free[s_eth_rx_free_count++] = index;
    }
    taskEXIT_CRITICAL();
}

static int u560_eth_update_link_state(void)
{
    uint32_t physr;
    ETH_MACConfigTypeDef mac_config;
    uint32_t speed_mode;

    physr = (uint32_t)phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_PHYSR);
    eth_phy.phy_sr = physr;

    if ((physr & RTL8211F_PHYSR_LINK) == 0u) {
        s_eth_link_up = 0;
        if (s_u560_eth_link_logged != 0) {
            io_printf("[Ethernet] RTL8211F link down\r\n");
            s_u560_eth_link_logged = 0;
        }
        return 0;
    }

    if (HAL_ETH_GetMACConfig(&s_eth_handle, &mac_config) == HAL_OK) {
        speed_mode = ETH_PER1_CTRL_RESET_100M_TX_NO_DELAY;
        mac_config.PortSelect = GLO_ENABLE;
        mac_config.Speed = 0u;
        mac_config.DuplexMode = (physr & RTL8211F_PHYSR_DUPLEX) ?
                                ETH_FULLDUPLEX_MODE : ETH_HALFDUPLEX_MODE;

        switch (physr & RTL8211F_PHYSR_SPEED) {
        case RTL8211F_PHYSR_SPEED_1000MBPS:
            speed_mode = ETH_PER1_CTRL_RESET_1000M_TX_NO_DELAY;
            mac_config.PortSelect = GLO_DISABLE;
            break;

        case RTL8211F_PHYSR_SPEED_100MBPS:
            mac_config.Speed = ETH_SPEED_100M;
            break;

        default:
            break;
        }

        eth_phy_set_speed_mode(speed_mode);
        (void)HAL_ETH_SetMACConfig(&s_eth_handle, &mac_config);
    }

    s_eth_link_up = 1;
    if ((s_u560_eth_link_logged != 1) &&
        !((s_eth_hw_init_retry_count > U560_ETH_INIT_LOG_LIMIT) && (physr == 0xFFFFu))) {
        io_printf("[Ethernet] RTL8211F link up, PHYSR: 0x%x\r\n", physr);
        s_u560_eth_link_logged = 1;
    }

    return s_eth_link_up;
}

static void u560_eth_irq_handler(void)
{
    HAL_ETH_IRQHandler(&s_eth_handle);
}

void HAL_ETH_PHYCallback(void)
{
    BaseType_t woken;

    woken = pdFALSE;

    /* Read interrupt status to deassert the PHY link-change interrupt line. */
    (void)phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_INSR);

    if (s_eth_link_task_handle != NULL) {
        vTaskNotifyGiveFromISR(s_eth_link_task_handle, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void u560_eth_phy_gpio_irq(uint32_t pin, void *context)
{
    (void)pin;
    (void)context;
    HAL_ETH_PHYCallback();
}

static void u560_eth_phy_irq_init(void)
{
    gpio_mode_set(ETH_PHY_INT_PAD_NUM,GPIO_MODE_AF,GPIO_NO_PDPU,GPIO_LOW_SLEW_RATE);
    gpio_af_set(ETH_PHY_INT_PAD_NUM, GPIO_AF_7);

    gpio_ctrl_direction_set(ETH_PHY_INT_GPIO_NUM, GPIO_CTRL_DIRECTION_INPUT);
    gpio_ctrl_irq_register(ETH_PHY_INT_GPIO_NUM, u560_eth_phy_gpio_irq, NULL);
    gpio_ctrl_intr_enable(ETH_PHY_INT_GPIO_NUM, GPIO_CTRL_INTR_LOW_LEVEL);
}

static void u560_eth_phy_link_mode_init(void)
{
#if CONFIG_ETH_POLLING_EN
    /* Polling mode keeps the existing link worker timeout path and leaves
     * the PHY GPIO interrupt disabled. */
    return;
#else
    u560_eth_phy_irq_init();
#endif
}

void HAL_ETH_MspInit(ETH_HandleTypeDef *heth)
{
    (void)heth;

    (void)dw_clk_cfg(ETH_TX_CLK_CTRL, true);
    (void)dw_clk_on(ETH_TX_CLK_CTRL, true);
    (void)dw_clk_update(ETH_TX_CLK_CTRL);
    eth_phy_set_speed_mode(ETH_PER1_CTRL_RESET_1000M_TX_NO_DELAY);
    bsp_gic_set_priority_trigger(U560_ETH_IRQ_ID, 0x90u, 0u);
    bsp_gic_set_target_cpu0(U560_ETH_IRQ_ID);
    bsp_gic_register_handler(U560_ETH_IRQ_ID, u560_eth_irq_handler);
    bsp_gic_enable(U560_ETH_IRQ_ID);
}

void HAL_ETH_MspDeInit(ETH_HandleTypeDef *heth)
{
    (void)heth;
}

void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
    *buff = u560_eth_rx_pool_acquire();
}

void HAL_ETH_RxLinkCallback(void **pStart, void **pEnd, uint8_t *buff, uint16_t length)
{
    (void)length;

    if (*pStart == NULL) {
        *pStart = buff;
    }
    *pEnd = buff;
}

void HAL_ETH_TxFreeCallback(uint32_t *buff)
{
    /* TX data is always copied to static s_eth_tx_buf; nothing to free. */
    (void)buff;
}

static void u560_eth_tx_release_complete(ETH_HandleTypeDef *heth, BaseType_t *woken)
{
    (void)HAL_ETH_ReleaseTxPacket(heth);

    if (s_eth_tx_sem != NULL) {
        xSemaphoreGiveFromISR(s_eth_tx_sem, woken);
    }
}

void HAL_ETH_RxCpltCallback(ETH_HandleTypeDef *heth)
{
    BaseType_t woken;

    (void)heth;
    woken = pdFALSE;

    if (s_eth_rx_task != NULL) {
        vTaskNotifyGiveFromISR(s_eth_rx_task, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void HAL_ETH_TxCpltCallback(ETH_HandleTypeDef *heth)
{
    BaseType_t woken;

    woken = pdFALSE;
    u560_eth_tx_release_complete(heth, &woken);
    portYIELD_FROM_ISR(woken);
}

void HAL_ETH_ErrorCallback(ETH_HandleTypeDef *heth)
{
    BaseType_t woken = pdFALSE;

    s_eth_tx_irq_err_count++;

    /* RBU (Receive Buffer Unavailable): the RX DMA stalled because
     * ETH_UpdateDescriptor could not get a free buffer.  Wake eth_rx_task
     * so it drains completed descriptors, releases pool buffers, and
     * ETH_UpdateDescriptor can refill descriptors and write the tail
     * register to restart the DMA.  Do NOT call io_printf here — UART
     * blocking-TX inside an ISR stalls all interrupts for several ms and
     * causes further RBU events. */
    if ((heth->DMAErrorCode & ETH_DMAC0SR_RBU) != 0U) {
        if (s_eth_rx_task != NULL) {
            vTaskNotifyGiveFromISR(s_eth_rx_task, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

static err_t u560_eth_low_level_init(struct netif *netif)
{
    netif->hwaddr_len = ETH_HWADDR_LEN;
    memcpy(netif->hwaddr, s_eth_mac, sizeof(s_eth_mac));
    netif->mtu = 1500;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;
#ifdef NETIF_FLAG_ETHERNET
    netif->flags |= NETIF_FLAG_ETHERNET;
#endif
#if LWIP_IPV6
    netif->flags |= NETIF_FLAG_MLD6;
#endif
    return ERR_OK;
}

static err_t u560_eth_linkoutput(struct netif *netif, struct pbuf *p)
{
    ETH_BufferTypeDef tx_buf;
    ETH_TxPacketConfig tx_config;
    uint32_t desc_index;
    uint16_t copied;

    (void)netif;

    if ((p == NULL) || (p->tot_len == 0u)) {
        return ERR_OK;
    }

    if (p->tot_len > ETH_TX_BUF_SIZE) {
        return ERR_BUF;
    }

    if (s_eth_handle.gState != HAL_ETH_STATE_STARTED) {
        uint32_t prev_state = (uint32_t)s_eth_handle.gState;
        uint32_t prev_err = (uint32_t)s_eth_handle.ErrorCode;
        uint32_t prev_dma_err = (uint32_t)s_eth_handle.DMAErrorCode;
        uint32_t prev_mac_err = (uint32_t)s_eth_handle.MACErrorCode;

        if ((s_eth_handle.gState == HAL_ETH_STATE_ERROR) &&
            ((s_eth_handle.ErrorCode & HAL_ETH_ERROR_MAC) != 0U)) {
            s_eth_handle.ErrorCode &= (uint32_t)~HAL_ETH_ERROR_MAC;
            s_eth_handle.MACErrorCode = 0U;
            s_eth_handle.gState = HAL_ETH_STATE_READY;
        }

        if ((s_eth_handle.gState == HAL_ETH_STATE_READY) &&
            (HAL_ETH_Start_IT(&s_eth_handle) == HAL_OK)) {
            io_printf("[Ethernet] TX recovered ETH state=%lu->%lu err=0x%lx dma=0x%lx mac=0x%lx\r\n",
                      (unsigned long)prev_state,
                      (unsigned long)s_eth_handle.gState,
                      (unsigned long)prev_err,
                      (unsigned long)prev_dma_err,
                      (unsigned long)prev_mac_err);
        }
    }

    /* Acquire a TX slot before touching any descriptor or buffer.  The
     * semaphore starts at ETH_TXBUFNB so the first ETH_TXBUFNB calls return
     * immediately; subsequent calls block only until the oldest in-flight
     * frame completes (TxCpltCallback refills the slot).  This lets multiple
     * frames be queued in the DMA ring without holding the tcpip core lock
     * while waiting for DMA completion. */
    if (xSemaphoreTake(s_eth_tx_sem, pdMS_TO_TICKS(U560_ETH_TX_WAIT_MS)) != pdTRUE) {
        s_eth_tx_submit_err_count++;
        io_printf("[Ethernet] TX wait timeout: in_use=%u cur=%u err=0x%x\r\n",
                  (unsigned)s_eth_handle.TxDescList.BuffersInUse,
                  (unsigned)s_eth_handle.TxDescList.CurTxDesc,
                  (unsigned)s_eth_handle.ErrorCode);
        return ERR_TIMEOUT;
    }

    desc_index = s_eth_handle.TxDescList.CurTxDesc;
    if (desc_index >= ETH_TXBUFNB) {
        (void)xSemaphoreGive(s_eth_tx_sem);
        return ERR_IF;
    }

    /* Copy pbuf chain into the cacheable TX buffer.  CPU writes hit the L1/L2
     * cache rather than the slow NC memory bus.  After the copy we clean (flush)
     * the affected cache lines so that the DMA reads the written data from DDR
     * rather than stale old values.  This is the TX analogue of the RX path
     * where we invalidate before pbuf_take. */
    /* Fast NAT can hand us a netbuf-backed PBUF_REF whose body was never
     * CPU-synced (header-only RX maintenance); make the source valid before
     * the copy so the DMA reads current payload bytes. */
    {
        struct pbuf *q;
        for (q = p; q != NULL; q = q->next) uni_netbuf_cpu_read_range_len(q->payload, q->len);
    }
    copied = pbuf_copy_partial(p, s_eth_tx_buf[desc_index], p->tot_len, 0u);
    if (copied != p->tot_len) {
        (void)xSemaphoreGive(s_eth_tx_sem);
        return ERR_BUF;
    }

    // 打印发送信息
#if BW_IP_DEBUG
    u560_eth_print_tx_packet_info(p);
#endif
    u560_log_icmp6_pbuf_once("TX", p, &s_icmp6_tx_log_budget);


    bsp_dcache_clean_range((uintptr_t)s_eth_tx_buf[desc_index], (size_t)p->tot_len);

    memset(&tx_buf, 0, sizeof(tx_buf));
    tx_buf.buffer = s_eth_tx_buf[desc_index];
    tx_buf.len = p->tot_len;

    memset(&tx_config, 0, sizeof(tx_config));
    tx_config.Length = p->tot_len;
    tx_config.TxBuffer = &tx_buf;
    tx_config.pData = (uint8_t *)s_eth_tx_buf[desc_index];

    if (HAL_ETH_Transmit_IT(&s_eth_handle, &tx_config) != HAL_OK) {
        /* Submit failed; release the static buffer slot and return the
         * semaphore count so future TXes are not permanently starved. */
        (void)HAL_ETH_ReleaseTxPacket(&s_eth_handle);
        (void)xSemaphoreGive(s_eth_tx_sem);
        s_eth_tx_submit_err_count++;
        s_eth_tx_no_desc_count++;
        if ((s_eth_tx_no_desc_count <= 4u) || ((s_eth_tx_no_desc_count & 0xffu) == 0u)) {
            io_printf("[Ethernet] TX submit failed: busy=%u submit=%u in_use=%u cur=%u err=0x%x\r\n",
                      (unsigned)s_eth_tx_no_desc_count,
                      (unsigned)s_eth_tx_submit_err_count,
                      (unsigned)s_eth_handle.TxDescList.BuffersInUse,
                      (unsigned)s_eth_handle.TxDescList.CurTxDesc,
                      (unsigned)s_eth_handle.ErrorCode);
        }
        return ERR_MEM;
    }

    /* Frame submitted — TxCpltCallback will call HAL_ETH_ReleaseTxPacket and
     * give the semaphore back when the DMA finishes.  Do NOT wait here:
     * returning now releases the tcpip core lock so RX processing can
     * continue while the hardware drains the TX queue. */
    return ERR_OK;
}

static err_t u560_eth_netif_init(struct netif *netif)
{
    netif->name[0] = 'e';
    netif->name[1] = '0';
    netif->output = etharp_output;
    netif->linkoutput = u560_eth_linkoutput;
#if LWIP_IPV6
    netif->output_ip6 = ethip6_output;
#endif
    return u560_eth_low_level_init(netif);
}

static int u560_eth_hw_init(void)
{
    memset(&s_eth_handle, 0, sizeof(s_eth_handle));
    u560_eth_rx_pool_init();
    s_eth_link_up = 0;
    s_u560_eth_link_logged = -1;
    s_eth_tx_no_desc_count = 0U;
    s_eth_tx_submit_err_count = 0U;
    s_eth_tx_irq_err_count = 0U;

    if (s_eth_tx_sem == NULL) {
        s_eth_tx_sem = xSemaphoreCreateCounting(U560_ETH_TX_SEM_MAX_COUNT, ETH_TXBUFNB);
        if (s_eth_tx_sem == NULL) {
            return -1;
        }
    }

    s_eth_handle.Instance = ETH;
    s_eth_handle.Init.MACAddr = s_eth_mac;
    s_eth_handle.Init.MediaInterface = HAL_ETH_RGMII_MODE;
    s_eth_handle.Init.TxDesc = s_eth_tx_desc;
    s_eth_handle.Init.RxDesc = s_eth_rx_desc;
    s_eth_handle.Init.RxBuffLen = ETH_RX_BUF_SIZE;

    if (eth_phy_init(0u) != E_OK) {
        return -1;
    }

    if (HAL_ETH_Init(&s_eth_handle) != HAL_OK) {
        return -1;
    }

    u560_eth_phy_link_mode_init();

    if (HAL_ETH_Start_IT(&s_eth_handle) != HAL_OK) {
        return -1;
    }

    s_eth_hw_init_retry_count = 0u;

    return 0;
}

static void u560_eth_rx_task(void *arg)
{
    uint32_t retry_count = 0u;

    (void)arg;

    while (u560_eth_hw_init() != 0) {
        retry_count++;
        s_eth_hw_init_retry_count = retry_count;
        if (retry_count <= U560_ETH_INIT_LOG_LIMIT) {
            io_printf("eth: hardware init retry state=%lu err=0x%lx dma=0x%lx mac=0x%lx\r\n",
                      (unsigned long)s_eth_handle.gState,
                      (unsigned long)s_eth_handle.ErrorCode,
                      (unsigned long)s_eth_handle.DMAErrorCode,
                      (unsigned long)s_eth_handle.MACErrorCode);
        } else if (retry_count == (U560_ETH_INIT_LOG_LIMIT + 1u)) {
            io_printf("eth: hardware init retry logs suppressed after %lu attempts\r\n",
                      (unsigned long)U560_ETH_INIT_LOG_LIMIT);
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));

        for (;;) {
            uint16_t length;
            struct pbuf *p;
            void *packet = NULL;

            if (HAL_ETH_ReadData(&s_eth_handle, &packet) != HAL_OK) {
                break;
            }

            length = (uint16_t)s_eth_handle.RxDescList.RxDataLength;
            if (packet == NULL || length == 0u || length > ETH_RX_BUF_SIZE) {
                u560_eth_rx_pool_release((uint8_t *)packet);
                continue;
            }
            u560_log_icmp6_frame_bytes("RX", (const uint8_t *)packet, length,
                                       &s_icmp6_rx_log_budget);
#if BW_IP_DEBUG
            u560_eth_print_rx_packet_info(packet);
#endif


            /* PBUF_RAW_TX keeps WiFi TX headroom for direct bridge forwarding
             * to wl0, avoiding a second full-frame copy in WiFi linkoutput(). */
            p = pbuf_alloc(PBUF_RAW_TX, length, PBUF_POOL);
            if (p != NULL) {
                /* Invalidate L1 cache lines for this pool slot before
                 * reading.  DMA wrote to DDR directly (bypassing L1); the
                 * L1 may still hold data from the previous frame that used
                 * this slot.  After invalidation pbuf_take reads from DDR
                 * and L1 fills in 32-byte bursts — far faster than NC. */
                bsp_dcache_invalidate_range((uintptr_t)packet, (size_t)length);
                pbuf_take(p, packet, length);
            }
            u560_eth_rx_pool_release((uint8_t *)packet);

            if (p != NULL) {
                err_t input_err;

#if LWIP_TCPIP_CORE_LOCKING && BRIDGEIF_PORT_NETIFS_OUTPUT_DIRECT
                LOCK_TCPIP_CORE();
                input_err = g_eth_netif.input(p, &g_eth_netif);
                UNLOCK_TCPIP_CORE();
#else
                input_err = g_eth_netif.input(p, &g_eth_netif);
#endif
                if (input_err != ERR_OK) {
                    pbuf_free(p);
                }
            }
        }
    }
}

static void u560_eth_link_task(void *arg)
{
    int link_prev;

    (void)arg;
    link_prev = 0;

    for (;;) {
        int link_now;

        /* In interrupt mode, PHY callbacks wake the task immediately.
         * In polling mode, the timeout drives periodic link checks. */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(U560_ETH_LINK_POLL_MS));
        link_now = u560_eth_update_link_state();

        if (link_now && !link_prev) {
            LOCK_TCPIP_CORE();
            netif_set_link_up(&g_eth_netif);
            UNLOCK_TCPIP_CORE();
        } else if (!link_now && link_prev) {
            LOCK_TCPIP_CORE();
            netif_set_link_down(&g_eth_netif);
            UNLOCK_TCPIP_CORE();
        }

        link_prev = link_now;
    }
}

err_t eth_netif_add(const uint8_t mac[6])
{
    memcpy(s_eth_mac, mac, sizeof(s_eth_mac));
    if (u560_lwip_ensure_ready() != 0) {
        return ERR_IF;
    }
    if (netif_add(&g_eth_netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, NULL,
                  u560_eth_netif_init, tcpip_input) == NULL) {
        return ERR_IF;
    }

    if (bridgeif_add_port(&g_br_lan_netif, &g_eth_netif) != ERR_OK) {
        return ERR_IF;
    }

    if (u560_netmgr_register_netif_ex(&g_eth_netif,
                                      U560_NETIF_KIND_ETHERNET,
                                      "eth",
                                      U560_NETIF_ROLE_LAN,
                                      0) != 0) {
        return ERR_IF;
    }
    netif_set_up(&g_eth_netif);

    return ERR_OK;
}
err_t eth_netif_start(void)
{
    /* eth_rx must run at lower priority than the tcpip thread
     * (TCPIP_THREAD_PRIO = configMAX_PRIORITIES - 7) so that tcpip can
     * preempt eth_rx immediately after each packet is posted to the tcpip
     * mailbox.  This ensures pbufs are freed promptly and the RX pool is
     * not exhausted by in-flight packets. */
    if (xTaskCreate(u560_eth_rx_task, "eth_rx", 2048,
                    NULL, configMAX_PRIORITIES - 8, &s_eth_rx_task) != pdPASS) {
        return ERR_MEM;
    }

    if (xTaskCreate(u560_eth_link_task, "eth_lnk", 512,
                    NULL, tskIDLE_PRIORITY + 1, &s_eth_link_task_handle) != pdPASS) {
        return ERR_MEM;
    }
    return ERR_OK;
}


err_t eth_netif_set_lan_addr(const char *ip_text, const char *mask_text)
{
    ip4_addr_t ip;
    ip4_addr_t mask;
    ip4_addr_t gw;

    if ((ip_text == NULL) || (mask_text == NULL)) {
        return ERR_ARG;
    }

    if (!ip4addr_aton(ip_text, &ip) || !ip4addr_aton(mask_text, &mask)) {
        return ERR_VAL;
    }

    gw = ip;
    LOCK_TCPIP_CORE();
    netif_set_addr(&g_eth_netif, &ip, &mask, &gw);
    UNLOCK_TCPIP_CORE();
    return ERR_OK;
}

void eth_netif_force_rebind(void)
{
    int32_t bmcr;
    uint16_t bmcr_up;

    LOCK_TCPIP_CORE();
    netif_set_link_down(&g_eth_netif);
    UNLOCK_TCPIP_CORE();
    s_eth_link_up = 0;

    bmcr = phy_read_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR);
    if (bmcr < 0) {
        if (s_eth_link_task_handle != NULL) {
            xTaskNotifyGive(s_eth_link_task_handle);
        }
        return;
    }

    (void)phy_write_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR,
                        (uint16_t)bmcr | RTL8211F_BMCR_POWER_DOWN);
    vTaskDelay(pdMS_TO_TICKS(U560_ETH_REBIND_DOWN_MS));

    bmcr_up = ((uint16_t)bmcr | RTL8211F_BMCR_AN_EN | RTL8211F_BMCR_RESTART_AN) &
              (uint16_t)(~RTL8211F_BMCR_POWER_DOWN);
    (void)phy_write_reg(RTL8211F_PHY_ADDR, RTL8211F_BMCR, bmcr_up);

    if (s_eth_link_task_handle != NULL) {
        xTaskNotifyGive(s_eth_link_task_handle);
    }
}

#if BW_IP_DEBUG
/**
 * @brief 打印以太网数据包信息
 * @param packet 数据包指针
 */
void u560_eth_print_rx_packet_info(void *packet)
{
    // 打印数据包信息，判断是否是ICMP包
    uint8_t *eth_frame = (uint8_t *)packet;
    // 以太网帧类型（偏移12-13字节）
    uint16_t eth_type = (eth_frame[12] << 8) | eth_frame[13];
    
    if (eth_type == 0x0800) { // IPv4
        // IP头部（以太网帧后20字节）
        uint8_t *ip_header = eth_frame + 14;
        // IP协议类型（偏移9字节）
        uint8_t ip_proto = ip_header[9];
        
        // 打印信息
        io_printf("ETH frame type: 0x%04X, IP proto: %d", eth_type, ip_proto);
        
        if (ip_proto == 1) { // ICMP
            io_printf(" (ICMP packet)\n");
        } else if (ip_proto == 6) { // TCP
            io_printf(" (TCP packet)\n");
        } else if (ip_proto == 17) { // UDP
            io_printf(" (UDP packet)\n");
        } else {
            io_printf(" (Other protocol)\n");
        }
    } 
    else {
        io_printf("ETH frame type: 0x%04X (Non-IPv4)\n", eth_type);
    }
}

/**
 * @brief 打印以太网发送数据包信息
 * @param p pbuf数据包指针
 */
void u560_eth_print_tx_packet_info(struct pbuf *p)
{
    io_printf("ETH TX: len=%u\n", p->len);
    // 检查数据包是否包含以太网帧头和IP头部
    if (p->tot_len >= 34) { // 以太网帧头(14) + IP头部(20)
        uint8_t eth_header[14];
        uint8_t ip_header[20];
        uint16_t offset = 0;
        struct pbuf *q;
        
        // 从pbuf中复制以太网帧头
        for (q = p; q != NULL && offset < 14; q = q->next) {
            uint16_t copy_len = (14 - offset) < q->len ? (14 - offset) : q->len;
            memcpy(eth_header + offset, q->payload, copy_len);
            offset += copy_len;
        }
        
        // 检查以太网类型是否为IPv4
        uint16_t eth_type = (eth_header[12] << 8) | eth_header[13];
        if (eth_type == 0x0800) { // IPv4
            // 复制IP头部
            offset = 14;
            for (q = p; q != NULL && offset < 34; q = q->next) {
                uint16_t copy_len = (34 - offset) < q->len ? (34 - offset) : q->len;
                uint16_t payload_offset = offset - (q->tot_len - q->len);
                if (payload_offset < q->len) {
                    memcpy(ip_header + (offset - 14), (uint8_t *)q->payload + payload_offset, copy_len);
                }
                offset += copy_len;
            }
            
            // 提取IP协议类型
            uint8_t ip_proto = ip_header[9];
            
            // 打印协议类型
            io_printf("  IP proto: ");
            switch (ip_proto) {
                case 1:
                    io_printf("ICMP\n");
                    break;
                case 6:
                    io_printf("TCP\n");
                    break;
                case 17:
                    io_printf("UDP\n");
                    break;
                default:
                    io_printf("%d (Other)\n", ip_proto);
                    break;
            }
        }
    }
}
#endif
