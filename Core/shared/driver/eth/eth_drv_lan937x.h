#ifndef DRIVER_ETH_DRV_LAN937X_H_
#define DRIVER_ETH_DRV_LAN937X_H_

/*
 * Microchip LAN9372 Ethernet switch driver (SPI management interface).
 *
 * Handles power-up/reset sequencing, chip identification, RMII host port
 * (port 6) setup, 100BASE-T1 master/slave role selection and link status.
 *
 * The switch runs as a plain (unmanaged-style) L2 switch: no tail tagging, so
 * frames to/from the MCU on port 6 are ordinary Ethernet II frames.
 *
 * Not thread safe - call from a single task (task_eth).
 */

#include <stdint.h>
#include <stdbool.h>
#include "com_typ_common.h"

/* Datasheet port numbers (1-based) */
#define LAN937X_PORT_T1_1       1U
#define LAN937X_PORT_T1_2       2U
#define LAN937X_PORT_T1_3       3U
#define LAN937X_PORT_TX_4       4U   /* 100BASE-TX */
#define LAN937X_PORT_XMII_5     5U   /* RGMII/RMII 2 (unused on this board) */
#define LAN937X_PORT_XMII_6     6U   /* RMII to MCU */
#define LAN937X_PORT_T1_7       7U
#define LAN937X_PORT_T1_8       8U
#define LAN937X_NUM_PORTS       8U

#define LAN937X_HOST_PORT       LAN937X_PORT_XMII_6

typedef struct
{
    uint32_t chip_id;          /* masked chip ID, 0x00937200 for LAN9372 */
    uint8_t  chip_rev;
    uint8_t  host_port_xmii_ctrl_0_strap;  /* port 6 XMII_CTRL_0 as strapped (before any write) */
    uint8_t  host_port_xmii_ctrl_1_strap;  /* port 6 XMII_CTRL_1 as strapped (before any write) */
    uint32_t strap_val;                    /* latched straps, LAN937X_STRAP_* bits */
} lan937x_info_t;

/* Power up, reset and identify the switch. Leaves the switch stopped. */
status_t eth_drv_lan937x_power_up(void);

/* Remove power from the switch (holds it in reset). */
void eth_drv_lan937x_power_down(void);

/* Configure the switch for MAC-to-MAC RMII on port 6 and start forwarding. */
status_t eth_drv_lan937x_configure(void);

/*
 * Select 100BASE-T1 MASTER/SLAVE role on an internal T1 PHY port and restart
 * link training. Both ends of a T1 link must use opposite roles.
 */
status_t eth_drv_lan937x_set_t1_role(uint8_t port, bool master);

/* Read the host port's current XMII_CTRL_0/1 registers. */
status_t eth_drv_lan937x_get_host_xmii(uint8_t *ctrl_0, uint8_t *ctrl_1);

/* Returns true when the PHY on the given port reports link up. */
bool eth_drv_lan937x_port_link_up(uint8_t port);

/* Returns true when the T1 PHY on the port resolved as MASTER (valid only with link). */
bool eth_drv_lan937x_t1_is_master(uint8_t port);

/* Internal PHY register access through the switch's indirect VPHY window. */
status_t eth_drv_lan937x_phy_read(uint8_t port, uint8_t reg, uint16_t *value);
status_t eth_drv_lan937x_phy_write(uint8_t port, uint8_t reg, uint16_t value);

/* Raw switch register access (exposed for debugging). */
status_t eth_drv_lan937x_read8(uint32_t addr, uint8_t *value);
status_t eth_drv_lan937x_read16(uint32_t addr, uint16_t *value);
status_t eth_drv_lan937x_read32(uint32_t addr, uint32_t *value);
status_t eth_drv_lan937x_write8(uint32_t addr, uint8_t value);
status_t eth_drv_lan937x_write16(uint32_t addr, uint16_t value);
status_t eth_drv_lan937x_write32(uint32_t addr, uint32_t value);

/* Frame counters for one switch port, accumulated across clear-on-read MIB reads */
typedef struct
{
    uint32_t rx_good;       /* broadcast + multicast + unicast received into the port */
    uint32_t rx_crc_err;
    uint32_t rx_symbol_err;
    uint32_t rx_drop;
    uint32_t tx_good;       /* broadcast + multicast + unicast sent out of the port */
    uint32_t tx_drop;
} lan937x_port_counters_t;

/* Read one MIB counter (clear-on-read). index: LAN937X_MIB_* */
status_t eth_drv_lan937x_read_mib(uint8_t port, uint8_t index, uint64_t *value);

/* Read the port's MIB counters and add them to *acc. */
status_t eth_drv_lan937x_accumulate_counters(uint8_t port, lan937x_port_counters_t *acc);

const lan937x_info_t *eth_drv_lan937x_get_info(void);

#endif /* DRIVER_ETH_DRV_LAN937X_H_ */
