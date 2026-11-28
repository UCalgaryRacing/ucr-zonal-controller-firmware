#ifndef DRIVER_ETH_DRV_MAC_H_
#define DRIVER_ETH_DRV_MAC_H_

/*
 * STM32H7 ETH1 MAC + DMA driver, RMII, fixed 100 Mbit/s full duplex.
 *
 * Register-level (the HAL ETH module is not part of this project). Raw
 * Ethernet II frames in/out; no IP stack.
 *
 * The RMII 50 MHz reference clock is supplied by the LAN9372 switch, so
 * eth_drv_mac_init() must be called AFTER the switch is powered and
 * configured, otherwise the DMA software reset never completes and init
 * returns ERROR_TIMEOUT.
 *
 * Concurrency: eth_drv_mac_transmit() and eth_drv_mac_receive() may be called
 * from different tasks, but each must only be called from one task at a time
 * (callers serialise TX with a mutex in eth_svc_link).
 */

#include <stdint.h>
#include <stdbool.h>
#include "com_typ_common.h"

#define ETH_MAC_ADDR_LEN        6U
#define ETH_HEADER_LEN          14U
#define ETH_MIN_FRAME_LEN       60U     /* without FCS */
#define ETH_MAX_FRAME_LEN       1518U   /* with FCS */
#define ETH_MAX_PAYLOAD_LEN     1500U

typedef struct
{
    uint32_t tx_frames;
    uint32_t tx_busy;           /* no free TX descriptor */
    uint32_t tx_errors;
    uint32_t rx_frames;
    uint32_t rx_errors;
    uint32_t rx_buffer_unavail;
    uint32_t fatal_bus_errors;
} eth_mac_stats_t;

/* Called from ISR context when one or more frames have been received. */
typedef void (*eth_mac_rx_notify_t)(void);

/*
 * Check for the 50 MHz RMII REF_CLK on PA1 by sampling the pin. Returns the
 * number of level transitions seen in a fixed sample window (0 = no clock).
 * Safe to call before eth_drv_mac_init().
 */
uint32_t eth_drv_mac_ref_clk_transitions(void);

#define ETH_MAC_REF_CLK_MIN_TRANSITIONS   64U   /* below this, treat REF_CLK as absent */

/* Edge counts on every RMII input driven by the switch (bring-up diagnostics). */
typedef struct
{
    uint32_t ref_clk_pa1;   /* should be the only one toggling at idle (50 MHz) */
    uint32_t crs_dv_pa7;    /* idle low unless frames arrive */
    uint32_t rxd0_pc4;
    uint32_t rxd1_pc5;
} eth_mac_rmii_activity_t;

void eth_drv_mac_sample_rmii_inputs(eth_mac_rmii_activity_t *act);

status_t eth_drv_mac_init(const uint8_t mac_addr[ETH_MAC_ADDR_LEN], eth_mac_rx_notify_t rx_notify);

/*
 * Queue one complete Ethernet frame (dst, src, ethertype, payload; no FCS).
 * Frames shorter than 60 bytes are zero-padded. Data is copied; returns
 * ERROR_BUSY if all TX descriptors are in flight.
 */
status_t eth_drv_mac_transmit(const uint8_t *frame, uint16_t len);

/*
 * Non-blocking receive. Copies the next good frame (without FCS) into buf.
 * Returns the frame length, or 0 if nothing is pending. Errored frames are
 * dropped and counted.
 */
uint16_t eth_drv_mac_receive(uint8_t *buf, uint16_t buf_len);

bool eth_drv_mac_is_initialised(void);

void eth_drv_mac_get_address(uint8_t mac_addr[ETH_MAC_ADDR_LEN]);

const eth_mac_stats_t *eth_drv_mac_get_stats(void);

#endif /* DRIVER_ETH_DRV_MAC_H_ */
