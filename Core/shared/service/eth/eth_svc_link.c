#include "eth_svc_link.h"
#include "eth_config.h"
#include "eth_drv_mac.h"
#include "eth_drv_lan937x.h"
#include "eth_drv_lan937x_regs.h"

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"

#include <string.h>

#define ETH_LINK_FRAME_HDR_LEN      (ETH_HEADER_LEN + ETH_LINK_HEADER_LEN)
#define ETH_LINK_HEARTBEAT_LEN      6U
#define ETH_LINK_LINK_POLL_MS       100U
#define ETH_LINK_TX_MUTEX_WAIT_MS   5U

static const uint8_t k_broadcast_mac[ETH_MAC_ADDR_LEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static uint8_t g_own_mac[ETH_MAC_ADDR_LEN];
static bool g_ready = false;
static eth_link_init_result_t g_init_result = ETH_LINK_INIT_ERR_SWITCH_SPI;

static osThreadId_t g_rx_thread;
static uint32_t g_rx_thread_flag;
static osMutexId_t g_tx_mutex;

static uint8_t g_tx_frame[ETH_HEADER_LEN + 1500U];
static uint8_t g_rx_frame[ETH_HEADER_LEN + 1500U + 4U];
static uint16_t g_tx_seq;

static eth_link_rx_cb_t g_handlers[ETH_LINK_NUM_MSG_IDS];
static eth_link_peer_t g_peers[ETH_NODE_ID_MAX + 1U];
static eth_link_stats_t g_stats;
static eth_link_diag_t g_diag;

static bool g_t1_link_up;
static bool g_t1_master;
static uint32_t g_last_heartbeat_ms;
static uint32_t g_last_link_poll_ms;
static uint32_t g_now_ms;          /* latest time passed to periodic() */

/*============================================================================*/
/* Helpers                                                                    */
/*============================================================================*/

static inline void put_u16(uint8_t *p, uint16_t v)  { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline uint16_t get_u16(const uint8_t *p)    { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static inline void put_u32(uint8_t *p, uint32_t v)  { put_u16(p, (uint16_t)v); put_u16(p + 2, (uint16_t)(v >> 16)); }
static inline uint32_t get_u32(const uint8_t *p)    { return (uint32_t)get_u16(p) | ((uint32_t)get_u16(p + 2) << 16); }

/* Locally administered unicast MAC: 02:55:43:52:<uid hash>:<node id> ("UCR") */
static void eth_link_make_mac(uint8_t mac[ETH_MAC_ADDR_LEN])
{
    uint32_t uid = HAL_GetUIDw0() ^ HAL_GetUIDw1() ^ HAL_GetUIDw2();
    uint8_t hash = (uint8_t)(uid ^ (uid >> 8) ^ (uid >> 16) ^ (uid >> 24));

    mac[0] = 0x02U;
    mac[1] = 0x55U;
    mac[2] = 0x43U;
    mac[3] = 0x52U;
    mac[4] = hash;
    mac[5] = (uint8_t)ETH_CONFIG_NODE_ID;
}

static void eth_link_rx_isr(void)
{
    if (g_rx_thread != NULL)
    {
        (void)osThreadFlagsSet(g_rx_thread, g_rx_thread_flag);
    }
}

/*============================================================================*/
/* Built-in handlers                                                          */
/*============================================================================*/

static void eth_link_handle_heartbeat(const eth_link_msg_info_t *info,
                                      const uint8_t *payload, uint16_t len)
{
    eth_link_peer_t *peer = &g_peers[info->src_node];

    if (len < ETH_LINK_HEARTBEAT_LEN)
    {
        g_stats.rx_dropped++;
        return;
    }

    peer->last_heartbeat.uptime_ms = get_u32(&payload[0]);
    peer->last_heartbeat.node_id   = payload[4];
    peer->last_heartbeat.flags     = payload[5];
}

static void eth_link_handle_echo(const eth_link_msg_info_t *info,
                                 const uint8_t *payload, uint16_t len)
{
    (void)eth_svc_link_send(info->src_node, ETH_MSG_ID_ECHO_REPLY, payload, len);
}

/*============================================================================*/
/* Init                                                                       */
/*============================================================================*/

eth_link_init_result_t eth_svc_link_init(void *rx_thread, uint32_t rx_thread_flag)
{
    status_t st;

    g_ready = false;
    {
        uint32_t attempts = g_diag.attempts + 1U;
        memset(&g_diag, 0, sizeof(g_diag));
        g_diag.attempts = attempts;
    }
    g_rx_thread = (osThreadId_t)rx_thread;
    g_rx_thread_flag = rx_thread_flag;

    if (g_tx_mutex == NULL)
    {
        g_tx_mutex = osMutexNew(NULL);
        if (g_tx_mutex == NULL)
        {
            g_diag.result = g_init_result = ETH_LINK_INIT_ERR_RTOS;
            return g_init_result;
        }
    }

    /* 1. Switch: power, reset, identify */
    st = eth_drv_lan937x_power_up();
    if (st != OK)
    {
        g_diag.result = g_init_result = (st == ERROR_NOT_SUPPORTED) ? ETH_LINK_INIT_ERR_SWITCH_ID
                                                    : ETH_LINK_INIT_ERR_SWITCH_SPI;
        return g_init_result;
    }

    /* 2. Switch config (also unlocks internal PHY access), then T1 role */
    if (eth_drv_lan937x_configure() != OK)
    {
        g_diag.result = g_init_result = ETH_LINK_INIT_ERR_SWITCH_CFG;
        return g_init_result;
    }

    if (eth_drv_lan937x_set_t1_role(ETH_CONFIG_T1_LINK_PORT, ETH_CONFIG_T1_LINK_MASTER) != OK)
    {
        g_diag.result = g_init_result = ETH_LINK_INIT_ERR_T1_ROLE;
        return g_init_result;
    }

    {
        const lan937x_info_t *info = eth_drv_lan937x_get_info();
        g_diag.switch_chip_id    = info->chip_id;
        g_diag.switch_chip_rev   = info->chip_rev;
        g_diag.switch_strap_val  = info->strap_val;
        g_diag.xmii_ctrl_0_strap = info->host_port_xmii_ctrl_0_strap;
        g_diag.xmii_ctrl_1_strap = info->host_port_xmii_ctrl_1_strap;
    }

    /*
     * 3. The STM32 ETH DMA cannot leave reset without the 50 MHz RMII REF_CLK
     * from the switch. Check for it first; if absent, try the switch's other
     * RMII clock-select setting before giving up.
     */
    osDelay(2U);
    eth_drv_mac_sample_rmii_inputs(&g_diag.rmii_inputs);
    g_diag.refclk_transitions = g_diag.rmii_inputs.ref_clk_pa1;
    if (g_diag.refclk_transitions < ETH_MAC_REF_CLK_MIN_TRANSITIONS)
    {
        bool strapped_sel = (g_diag.xmii_ctrl_1_strap & LAN937X_PORT_RMII_CLK_SEL) != 0U;

        if (eth_drv_lan937x_set_rmii_clk_sel(!strapped_sel) == OK)
        {
            osDelay(2U);
            eth_drv_mac_sample_rmii_inputs(&g_diag.rmii_inputs_alt);
            g_diag.refclk_transitions_alt = g_diag.rmii_inputs_alt.ref_clk_pa1;
            if (g_diag.refclk_transitions_alt >= ETH_MAC_REF_CLK_MIN_TRANSITIONS)
            {
                g_diag.rmii_clk_sel_toggled = true;
            }
            else
            {
                (void)eth_drv_lan937x_set_rmii_clk_sel(strapped_sel);
            }
        }
    }
    (void)eth_drv_lan937x_get_host_xmii(&g_diag.xmii_ctrl_0_final, &g_diag.xmii_ctrl_1_final);

    if ((g_diag.refclk_transitions < ETH_MAC_REF_CLK_MIN_TRANSITIONS) && !g_diag.rmii_clk_sel_toggled)
    {
        g_diag.result = g_init_result = ETH_LINK_INIT_ERR_NO_REFCLK;
        return g_init_result;
    }

    /* 4. MCU MAC */
    eth_link_make_mac(g_own_mac);
    g_diag.mac_status = eth_drv_mac_init(g_own_mac, eth_link_rx_isr);
    if (g_diag.mac_status != OK)
    {
        g_diag.result = g_init_result = ETH_LINK_INIT_ERR_MAC;
        return g_init_result;
    }

    memset(g_peers, 0, sizeof(g_peers));
    memset(&g_stats, 0, sizeof(g_stats));
    g_handlers[ETH_MSG_ID_HEARTBEAT]    = eth_link_handle_heartbeat;
    g_handlers[ETH_MSG_ID_ECHO_REQUEST] = eth_link_handle_echo;

    g_t1_link_up = false;
    g_t1_master = false;
    g_last_heartbeat_ms = 0U;
    g_last_link_poll_ms = 0U;

    g_diag.result = g_init_result = ETH_LINK_INIT_OK;
    g_ready = true;
    return g_init_result;
}

void eth_svc_link_deinit(void)
{
    g_ready = false;
    HAL_NVIC_DisableIRQ(ETH_IRQn);
    eth_drv_lan937x_power_down();
}

/*============================================================================*/
/* TX                                                                         */
/*============================================================================*/

status_t eth_svc_link_send(uint8_t dst_node, uint8_t msg_id, const void *payload, uint16_t len)
{
    const uint8_t *dst_mac = k_broadcast_mac;
    uint8_t *f = g_tx_frame;
    status_t st;

    if (!g_ready)
    {
        return ERROR_NOT_INITIALIZED;
    }
    if ((len > ETH_LINK_MAX_PAYLOAD) || ((len > 0U) && (payload == NULL)) ||
        (dst_node > ETH_NODE_ID_MAX))
    {
        return ERROR_INVALID_PARAM;
    }

    if (osMutexAcquire(g_tx_mutex, ETH_LINK_TX_MUTEX_WAIT_MS) != osOK)
    {
        g_stats.tx_errors++;
        return ERROR_BUSY;
    }

    if ((dst_node != ETH_NODE_ID_BROADCAST) && g_peers[dst_node].known)
    {
        dst_mac = g_peers[dst_node].mac;
    }

    memcpy(&f[0], dst_mac, ETH_MAC_ADDR_LEN);
    memcpy(&f[6], g_own_mac, ETH_MAC_ADDR_LEN);
    f[12] = (uint8_t)(ETH_LINK_ETHERTYPE >> 8);
    f[13] = (uint8_t)(ETH_LINK_ETHERTYPE & 0xFFU);

    f[14] = ETH_LINK_PROTOCOL_VERSION;
    f[15] = msg_id;
    f[16] = (uint8_t)ETH_CONFIG_NODE_ID;
    f[17] = dst_node;
    put_u16(&f[18], g_tx_seq);
    put_u16(&f[20], len);
    if (len > 0U)
    {
        memcpy(&f[ETH_LINK_FRAME_HDR_LEN], payload, len);
    }

    st = eth_drv_mac_transmit(f, (uint16_t)(ETH_LINK_FRAME_HDR_LEN + len));
    if (st == OK)
    {
        g_tx_seq++;
        g_stats.tx_msgs++;
    }
    else
    {
        g_stats.tx_errors++;
    }

    (void)osMutexRelease(g_tx_mutex);
    return st;
}

static void eth_link_send_heartbeat(uint32_t now_ms)
{
    uint8_t hb[ETH_LINK_HEARTBEAT_LEN];
    uint8_t flags = 0U;

    if (g_t1_link_up) flags |= ETH_LINK_HB_FLAG_T1_LINK_UP;
    if (g_t1_master)  flags |= ETH_LINK_HB_FLAG_T1_MASTER;

    put_u32(&hb[0], now_ms);
    hb[4] = (uint8_t)ETH_CONFIG_NODE_ID;
    hb[5] = flags;

    (void)eth_svc_link_send(ETH_NODE_ID_BROADCAST, ETH_MSG_ID_HEARTBEAT, hb, sizeof(hb));
}

/*============================================================================*/
/* RX                                                                         */
/*============================================================================*/

static void eth_link_dispatch(const uint8_t *f, uint16_t len)
{
    eth_link_msg_info_t info;
    eth_link_peer_t *peer;
    uint16_t payload_len;
    uint16_t ethertype;

    if (len < ETH_LINK_FRAME_HDR_LEN)
    {
        g_stats.rx_dropped++;
        return;
    }

    ethertype = (uint16_t)(((uint16_t)f[12] << 8) | f[13]);
    if (ethertype != ETH_LINK_ETHERTYPE)
    {
        g_stats.rx_dropped++;
        return;
    }

    info.msg_id   = f[15];
    info.src_node = f[16];
    info.dst_node = f[17];
    info.seq      = get_u16(&f[18]);
    payload_len   = get_u16(&f[20]);
    memcpy(info.src_mac, &f[6], ETH_MAC_ADDR_LEN);

    if ((f[14] != ETH_LINK_PROTOCOL_VERSION) ||
        (info.src_node == ETH_NODE_ID_BROADCAST) || (info.src_node > ETH_NODE_ID_MAX) ||
        (info.src_node == (uint8_t)ETH_CONFIG_NODE_ID) ||
        ((info.dst_node != ETH_NODE_ID_BROADCAST) && (info.dst_node != (uint8_t)ETH_CONFIG_NODE_ID)) ||
        (payload_len > (uint16_t)(len - ETH_LINK_FRAME_HDR_LEN)))
    {
        g_stats.rx_dropped++;
        return;
    }

    /* Learn / refresh the sender */
    peer = &g_peers[info.src_node];
    if (peer->known && (info.seq != (uint16_t)(peer->last_seq + 1U)))
    {
        g_stats.rx_seq_gaps++;
    }
    memcpy(peer->mac, info.src_mac, ETH_MAC_ADDR_LEN);
    peer->known = true;
    peer->alive = true;
    peer->last_seq = info.seq;
    peer->last_rx_ms = g_now_ms;

    g_stats.rx_msgs++;

    if ((info.msg_id < ETH_LINK_NUM_MSG_IDS) && (g_handlers[info.msg_id] != NULL))
    {
        g_handlers[info.msg_id](&info, &f[ETH_LINK_FRAME_HDR_LEN], payload_len);
    }
    else
    {
        g_stats.rx_unhandled++;
    }
}

void eth_svc_link_process(void)
{
    uint16_t len;

    if (!g_ready)
    {
        return;
    }

    while ((len = eth_drv_mac_receive(g_rx_frame, (uint16_t)sizeof(g_rx_frame))) > 0U)
    {
        eth_link_dispatch(g_rx_frame, len);
    }
}

/*============================================================================*/
/* Periodic                                                                   */
/*============================================================================*/

void eth_svc_link_periodic(uint32_t now_ms)
{
    g_now_ms = now_ms;

    if (!g_ready)
    {
        return;
    }

    if ((now_ms - g_last_link_poll_ms) >= ETH_LINK_LINK_POLL_MS)
    {
        g_last_link_poll_ms = now_ms;
        g_t1_link_up = eth_drv_lan937x_port_link_up(ETH_CONFIG_T1_LINK_PORT);
        g_t1_master  = g_t1_link_up && eth_drv_lan937x_t1_is_master(ETH_CONFIG_T1_LINK_PORT);
    }

    if ((now_ms - g_last_heartbeat_ms) >= ETH_LINK_HEARTBEAT_PERIOD_MS)
    {
        g_last_heartbeat_ms = now_ms;
        eth_link_send_heartbeat(now_ms);
    }

    for (uint32_t n = 1U; n <= ETH_NODE_ID_MAX; n++)
    {
        eth_link_peer_t *peer = &g_peers[n];

        if (peer->alive && ((now_ms - peer->last_rx_ms) > ETH_LINK_PEER_TIMEOUT_MS))
        {
            peer->alive = false;
            g_stats.peer_timeouts++;
        }
    }
}

/*============================================================================*/
/* Queries / registration                                                     */
/*============================================================================*/

bool eth_svc_link_is_ready(void)
{
    return g_ready;
}

status_t eth_svc_link_register_rx(uint8_t msg_id, eth_link_rx_cb_t cb)
{
    if ((msg_id < ETH_MSG_ID_USER_BASE) || (msg_id >= ETH_LINK_NUM_MSG_IDS))
    {
        return ERROR_INVALID_PARAM;
    }

    g_handlers[msg_id] = cb;
    return OK;
}

eth_link_state_t eth_svc_link_get_state(void)
{
    if (!g_ready)
    {
        return ETH_LINK_STATE_OFF;
    }
    if (!g_t1_link_up)
    {
        return ETH_LINK_STATE_NO_LINK;
    }
    for (uint32_t n = 1U; n <= ETH_NODE_ID_MAX; n++)
    {
        if (g_peers[n].alive)
        {
            return ETH_LINK_STATE_PEER_ALIVE;
        }
    }
    return ETH_LINK_STATE_LINK_UP;
}

bool eth_svc_link_peer_alive(uint8_t node_id)
{
    return (node_id >= 1U) && (node_id <= ETH_NODE_ID_MAX) && g_peers[node_id].alive;
}

const eth_link_peer_t *eth_svc_link_get_peer(uint8_t node_id)
{
    return (node_id <= ETH_NODE_ID_MAX) ? &g_peers[node_id] : NULL;
}

const eth_link_stats_t *eth_svc_link_get_stats(void)
{
    return &g_stats;
}

const eth_link_diag_t *eth_svc_link_get_diag(void)
{
    return &g_diag;
}

eth_link_init_result_t eth_svc_link_get_init_result(void)
{
    return g_init_result;
}
