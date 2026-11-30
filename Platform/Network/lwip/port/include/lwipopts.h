/**
 * @file
 * lwIP configuration options
 * 
 * This file contains the configuration for lwIP 2.1.2.
 */

#ifndef LWIP_LWIPOPTS_H
#define LWIP_LWIPOPTS_H

#include "FreeRTOS.h"
#include "system_time_service.h"

/* Operating system integration */
#define NO_SYS                      0  /* Use operating system */
#define LWIP_FREERTOS               1  /* FreeRTOS integration */

/* Thread configuration */
#define TCPIP_THREAD_NAME           "tcpip"
#define TCPIP_THREAD_STACKSIZE      4096
#define TCPIP_THREAD_PRIO           (configMAX_PRIORITIES - 7)
#define DEFAULT_THREAD_STACKSIZE    1024
#define DEFAULT_THREAD_PRIO         (tskIDLE_PRIORITY + 1)
#define TCPIP_MBOX_SIZE             256

/* Memory configuration */
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (256*1024)
#define MEMP_NUM_SYS_TIMEOUT        (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 4)
#define MEMP_NUM_PBUF               128
/* MEMP_NUM_TCPIP_MSG_INPKT: must cover the maximum burst of frames that can
 * arrive before the tcpip thread drains the mailbox.  At 100 Mbps with
 * TCP_WND=256 KB a full window holds ~175 segments; double to be safe. */
#define MEMP_NUM_TCPIP_MSG_INPKT    256
#define MEMP_NUM_TCP_PCB            16
#define MEMP_NUM_UDP_PCB            8


#define MEMP_NUM_NETCONN             8
#define DEFAULT_UDP_RECVMBOX_SIZE    8
#define DEFAULT_TCP_RECVMBOX_SIZE    256
#define MEMP_NUM_NETBUF              16

/* MEMP_NUM_TCP_SEG: covers both TX unsent+unacked and RX OOO queues.
 * At 100 Mbps with 256 KB window: 175 segments per direction, 512 is the
 * safe headroom for two simultaneous TCP connections. */
#define MEMP_NUM_TCP_SEG            512
/* PBUF_POOL_SIZE: at 100 Mbps the TCP receive window (256 KB / 1460 B MSS)
 * can hold up to ~175 pool pbufs; increase to 512 to avoid pbuf_alloc
 * failures during bursty reception which cause silent frame drops, TCP
 * retransmissions and rate jitter. */
#define PBUF_POOL_SIZE              512

/* Protocol support */
#define LWIP_ARP                    1
#define LWIP_ICMP                   1
#define LWIP_UDP                    1
#define LWIP_TCP                    1
#define LWIP_DHCP                   1
#define LWIP_DNS                    1
#define DNS_MAX_SERVERS             4
#define LWIP_RAW                    1
#define SO_REUSE                    1
#define LWIP_SO_RCVTIMEO            1
#define LWIP_SO_SNDTIMEO            1
#define LWIP_SO_SNDRCVTIMEO_NONSTANDARD 1

/* Process RX inline under the core lock (no context switch per frame). */
#define LWIP_TCPIP_CORE_LOCKING_INPUT 1

/* Experiment: let bridge ports forward directly instead of always bouncing
 * through tcpip_thread, so USB RX posted buffers have a chance to complete
 * synchronously inside the bridge path. */
#define BRIDGEIF_PORT_NETIFS_OUTPUT_DIRECT 1

/* TCP configuration */
#define TCP_MSS                     1460
#define LWIP_WND_SCALE              1
#define TCP_RCV_SCALE               4
/* TCP receive window, in KiB, overridable from the build command line
 * (e.g. -DU560_TCP_WND_KB=384). PC->Board RNDIS throughput is window/RTT
 * limited: 256 KiB / ~10.5 ms ACK RTT ~= 200 Mbit/s. Measured 2026-10-19:
 * 384 KiB only deepens ACK RTT (10.5 -> 16.2 ms) without raising the rate -
 * the RX pipeline saturates near 190 Mbit/s, so the window is not the
 * binding constraint; keep 256 KiB as the default. */
#ifndef U560_TCP_WND_KB
#define U560_TCP_WND_KB             256
#endif
#define TCP_WND                     (U560_TCP_WND_KB * 1024)
#define TCP_SND_BUF                 (56 * 1024)
#define TCP_SND_QUEUELEN            ((TCP_SND_BUF / TCP_MSS) * 2)
#define TCP_WND_UPDATE_THRESHOLD    (TCP_WND / 8)
#define LWIP_NETIF_TX_SINGLE_PBUF   0
/* Reserve WiFi private TX headroom in RX pbufs that may be bridged to wl0.
 * This lets the AIC no-copy TX path prepend its host descriptor without an
 * extra bounce-buffer copy in linkoutput(). */
#define PBUF_LINK_ENCAPSULATION_HLEN 108

/* errno handling - let lwIP provide errno definitions */
#define LWIP_PROVIDE_ERRNO          1

/* Use system's struct timeval instead of lwIP's own definition */
#define LWIP_TIMEVAL_PRIVATE        0

/* Debug options - disabled by default */
#ifndef LWIP_DEBUG
#define LWIP_DEBUG                  0
#endif

#define BW_IP_DEBUG                 0
#define BW_NAT_DEBUG                0

/* Statistics options */
#define LWIP_STATS                  1
#define LINK_STATS                  1
#define MIB2_STATS                  1
#define TCP_STATS                   1
#define IP_STATS                    1

/* IPv6 support */
#define LWIP_IPV6                   1
#define LWIP_IPV6_MLD               1
#define LWIP_ICMP6                  1
#define MEMP_NUM_ND6_QUEUE          10
#define LWIP_ND6_NUM_NEIGHBORS      10
/* DHCPv6: both stateless (SLAAC-assist) and stateful (IA_NA) are compiled in.
 * The active mode per-netif is selected at runtime via dhcp6_enable_stateless()
 * or dhcp6_enable_stateful(). */
#define LWIP_IPV6_DHCP6             1
#define LWIP_IPV6_DHCP6_STATEFUL    1
/* Need one extra IPv6 address slot: slot-0 = linklocal, slot-1 = global */
#define LWIP_IPV6_NUM_ADDRESSES     2
/* Enable IPv6 forwarding between WAN and LAN interfaces */
#define LWIP_IPV6_FORWARD           1
/* Custom routing hook: resolves WAN/LAN shared-/64 routing ambiguity.
 * Both vi2 (WAN) and br1 (LAN) share the operator /64 prefix.  Without this
 * hook lwIP may route LAN-client SLAAC addresses back out vi2, triggering the
 * "do not bounce back on incoming interface" drop in ip6_forward and
 * silently discarding internet-to-LAN replies.  See u560_lwip_hooks.h. */
#define LWIP_HOOK_FILENAME              "u560_lwip_hooks.h"
#define LWIP_HOOK_IP6_ROUTE(src, dest)  u560_ip6_route_hook((src), (dest))

/* ---- lwIP httpd (MiFi web server) ---- */
#define LWIP_HTTPD                          1
#define LWIP_HTTPD_CGI                      1   /* Enable CGI callbacks */
#define LWIP_HTTPD_SSI                      0   /* No SSI (server-side includes) */
#define LWIP_HTTPD_SUPPORT_POST             1   /* Enable SD file upload handling */
#define LWIP_HTTPD_CUSTOM_FILES             1   /* Enable fs_open_custom() for LFS */
#define LWIP_HTTPD_DYNAMIC_FILE_READ        1   /* Enable fs_read_custom() incremental reads (file->data may be NULL) */
#define LWIP_HTTPD_MAX_CGI_PARAMETERS       16  /* Max URL query params per request */
#define LWIP_HTTPD_MAX_REQUEST_URI_LEN      511 /* Allow longer CGI query strings for web admin forms */
#define LWIP_HTTPD_POST_MAX_RESPONSE_URI_LEN 511
#define LWIP_HTTPD_MAX_CONNECTIONS          4   /* Max simultaneous HTTP connections */
#define LWIP_HTTPD_DYNAMIC_HEADERS          1   /* Auto Content-Type from extension */
#define HTTPD_SERVER_AGENT                  "lwIP/2.1.2 MiFi"
#define HTTPD_FSDATA_FILE                   "fsdata.c"  /* Fallback static FS data */
/* Extra PCBs for httpd connections (httpd uses MEMP_NUM_TCP_PCB) */
#define MEMP_NUM_ALTCP_PCB                  (LWIP_HTTPD_MAX_CONNECTIONS + 2)

/* ---- lwIP SNTP ---- */
#define SNTP_SERVER_DNS                     1
#define SNTP_MAX_SERVERS                    4
#define SNTP_CHECK_RESPONSE                 1
#define SNTP_STARTUP_DELAY                  0
#define SNTP_UPDATE_DELAY                   3600000UL
#define SNTP_SET_SYSTEM_TIME(sec)           u560_system_time_apply_sntp((sec))
#define SNTP_GET_SYSTEM_TIME(sec, us)       u560_system_time_export_sntp(&(sec), &(us))

#endif /* LWIP_LWIPOPTS_H */
