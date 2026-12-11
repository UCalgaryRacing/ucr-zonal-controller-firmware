#ifndef SERVICE_ETH_SVC_LINK_H_
#define SERVICE_ETH_SVC_LINK_H_

/*
 * Inter-controller Ethernet link service.
 *
 * Raw Layer-2 messaging between zonal controllers over the 100BASE-T1 link:
 *   MCU ETH (RMII) <-> LAN9372 port 6 <-> T1 port 1 <==cable==> peer
 *
 * Frame format (Ethernet II, EtherType 0x88B5 - IEEE local experimental):
 *
 *   | dst MAC (6) | src MAC (6) | 0x88B5 (2) | link header (8) | payload (0..1492) |
 *
 *   link header (little-endian):
 *     u8  version      ETH_LINK_PROTOCOL_VERSION
 *     u8  msg_id       see eth_svc_link_ids.h
 *     u8  src_node
 *     u8  dst_node     ETH_NODE_ID_BROADCAST for everyone
 *     u16 seq          per-sender counter
 *     u16 payload_len
 *
 * Each node broadcasts a heartbeat every ETH_LINK_HEARTBEAT_PERIOD_MS. Peers
 * learn each other's MAC from it, after which addressed messages are sent
 * unicast. A peer is considered alive while its heartbeats keep arriving.
 *
 * eth_svc_link_init/process/periodic are driven by task_eth. send/register
 * may be called from any task once eth_svc_link_is_ready() is true.
 */

#include <stdint.h>
#include <stdbool.h>
#include "com_typ_common.h"
#include "eth_svc_link_ids.h"
#include "eth_drv_mac.h"
#include "eth_drv_lan937x.h"

#define ETH_LINK_ETHERTYPE              0x88B5U
#define ETH_LINK_PROTOCOL_VERSION       1U
#define ETH_LINK_HEADER_LEN             8U
#define ETH_LINK_MAX_PAYLOAD            (1500U - ETH_LINK_HEADER_LEN)

#define ETH_LINK_HEARTBEAT_PERIOD_MS    100U
#define ETH_LINK_PEER_TIMEOUT_MS        500U
#define ETH_LINK_COUNTER_POLL_MS        1000U
#define ETH_LINK_NUM_MSG_IDS            64U     /* msg_id range 0x00..0x3F */

typedef enum
{
    ETH_LINK_STATE_OFF = 0,         /* not initialised / init failed */
    ETH_LINK_STATE_NO_LINK,         /* hardware up, T1 PHY has no link */
    ETH_LINK_STATE_LINK_UP,         /* T1 link up, no heartbeat from peer yet */
    ETH_LINK_STATE_PEER_ALIVE       /* bidirectional communication established */
} eth_link_state_t;

typedef enum
{
    ETH_LINK_INIT_OK = 0,
    ETH_LINK_INIT_ERR_SWITCH_SPI,   /* switch did not answer on SPI */
    ETH_LINK_INIT_ERR_SWITCH_ID,    /* unexpected chip ID */
    ETH_LINK_INIT_ERR_SWITCH_CFG,   /* switch configuration failed */
    ETH_LINK_INIT_ERR_T1_ROLE,      /* could not set T1 master/slave */
    ETH_LINK_INIT_ERR_NO_REFCLK,    /* no 50 MHz RMII REF_CLK on PA1 from the switch */
    ETH_LINK_INIT_ERR_MAC,          /* MCU MAC init failed even though REF_CLK toggles */
    ETH_LINK_INIT_ERR_RTOS          /* mutex allocation failed */
} eth_link_init_result_t;

typedef struct
{
    uint8_t  src_node;
    uint8_t  dst_node;
    uint8_t  msg_id;
    uint16_t seq;
    uint8_t  src_mac[6];
} eth_link_msg_info_t;

/* Called in task_eth context. payload is only valid during the call. */
typedef void (*eth_link_rx_cb_t)(const eth_link_msg_info_t *info,
                                 const uint8_t *payload, uint16_t len);

typedef struct
{
    uint32_t uptime_ms;
    uint8_t  node_id;
    uint8_t  flags;                 /* ETH_LINK_HB_FLAG_* */
} eth_link_heartbeat_t;

#define ETH_LINK_HB_FLAG_T1_LINK_UP     (1U << 0)
#define ETH_LINK_HB_FLAG_T1_MASTER      (1U << 1)

typedef struct
{
    uint32_t tx_msgs;
    uint32_t tx_errors;
    uint32_t rx_msgs;
    uint32_t rx_dropped;            /* wrong ethertype/version/length/destination */
    uint32_t rx_unhandled;          /* no handler registered */
    uint32_t rx_seq_gaps;           /* missed messages detected via seq */
    uint32_t peer_timeouts;
} eth_link_stats_t;

typedef struct
{
    bool     known;
    bool     alive;
    uint8_t  mac[6];
    uint32_t last_rx_ms;
    uint16_t last_seq;
    eth_link_heartbeat_t last_heartbeat;
} eth_link_peer_t;

/*--- driven by task_eth ----------------------------------------------------*/

/* Bring up switch + MAC. rx_thread is signalled with flags from the ETH ISR. */
eth_link_init_result_t eth_svc_link_init(void *rx_thread, uint32_t rx_thread_flag);

/* Shut the hardware down (used before an init retry). */
void eth_svc_link_deinit(void);

/* Drain and dispatch all pending received frames. */
void eth_svc_link_process(void);

/* Heartbeat, link polling and peer timeouts. Call at least every 10 ms with a ms timestamp. */
void eth_svc_link_periodic(uint32_t now_ms);

/*--- application API --------------------------------------------------------*/

bool eth_svc_link_is_ready(void);

/*
 * Send a message. dst_node = ETH_NODE_ID_BROADCAST or a node ID; addressed
 * messages go unicast once the peer's MAC has been learned, broadcast before.
 */
status_t eth_svc_link_send(uint8_t dst_node, uint8_t msg_id, const void *payload, uint16_t len);

/* Register a handler for msg_id (ETH_MSG_ID_USER_BASE..ETH_LINK_NUM_MSG_IDS-1). One handler per ID. */
status_t eth_svc_link_register_rx(uint8_t msg_id, eth_link_rx_cb_t cb);

eth_link_state_t eth_svc_link_get_state(void);

bool eth_svc_link_peer_alive(uint8_t node_id);

const eth_link_peer_t *eth_svc_link_get_peer(uint8_t node_id);

const eth_link_stats_t *eth_svc_link_get_stats(void);

eth_link_init_result_t eth_svc_link_get_init_result(void);

/* Bring-up diagnostics from the most recent init attempt (read in the debugger). */
typedef struct
{
    uint32_t attempts;
    eth_link_init_result_t result;
    uint32_t switch_chip_id;
    uint8_t  switch_chip_rev;
    uint32_t switch_strap_val;           /* latched straps (LAN937X_STRAP_* bits, reg 0x0210) */
    uint8_t  xmii_ctrl_0_strap;          /* port 6 XMII_CTRL_0 before firmware writes */
    uint8_t  xmii_ctrl_1_strap;          /* port 6 XMII_CTRL_1 before firmware writes */
    uint8_t  xmii_ctrl_0_final;
    uint8_t  xmii_ctrl_1_final;
    uint32_t refclk_transitions;         /* PA1 REF_CLK edges in the sample window (0 = no clock) */
    eth_mac_rmii_activity_t rmii_inputs; /* edges on every switch->MCU RMII line */

    /*
     * Switch frame counters, refreshed every ETH_LINK_COUNTER_POLL_MS.
     * host_port = port 6 (RMII to this MCU): rx = from MCU, tx = to MCU.
     * t1_port   = inter-controller T1 port:  rx = from cable, tx = to cable.
     */
    lan937x_port_counters_t host_port;
    lan937x_port_counters_t t1_port;
    status_t mac_status;                 /* eth_drv_mac_init() return value */
} eth_link_diag_t;

const eth_link_diag_t *eth_svc_link_get_diag(void);

#endif /* SERVICE_ETH_SVC_LINK_H_ */
