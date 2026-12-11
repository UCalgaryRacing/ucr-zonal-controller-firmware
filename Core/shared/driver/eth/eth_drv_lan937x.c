#include "eth_drv_lan937x.h"
#include "eth_drv_lan937x_regs.h"
#include "eth_config_pinout.h"

#include "cmsis_os2.h"

/*============================================================================*/
/* Timing                                                                     */
/*============================================================================*/

#define LAN937X_SPI_TIMEOUT_MS          10U
#define LAN937X_SUPPLY_SETTLE_MS        10U     /* > 4 ms strap hold after supplies (DS Table 5-12) */
#define LAN937X_POR_TIMEOUT_MS          200U
#define LAN937X_VPHY_TIMEOUT_MS         5U
#define LAN937X_T1_PWRDN_HOLD_MS        5U

static lan937x_info_t g_info;
static bool g_powered = false;

static void lan937x_sleep_ms(uint32_t ms)
{
    if (osKernelGetState() == osKernelRunning)
    {
        osDelay(ms);
    }
    else
    {
        HAL_Delay(ms);
    }
}

/*============================================================================*/
/* SPI transport                                                              */
/*============================================================================*/

static inline void lan937x_cs(bool asserted)
{
    HAL_GPIO_WritePin(ETH_SW_CS_GPIO_Port, ETH_SW_CS_Pin,
                      asserted ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void lan937x_build_cmd(uint8_t *buf, uint32_t op, uint32_t addr)
{
    uint32_t cmd = (op << LAN937X_SPI_OP_SHIFT) |
                   ((addr & LAN937X_SPI_ADDR_MASK) << LAN937X_SPI_ADDR_SHIFT);

    buf[0] = (uint8_t)(cmd >> 24);
    buf[1] = (uint8_t)(cmd >> 16);
    buf[2] = (uint8_t)(cmd >> 8);
    buf[3] = (uint8_t)(cmd);
}

/* Burst read/write of 1..4 bytes, big-endian on the wire, auto-incrementing address */
static status_t lan937x_xfer(uint32_t op, uint32_t addr, uint8_t *data, uint8_t len)
{
    uint8_t tx[8] = {0};
    uint8_t rx[8] = {0};
    HAL_StatusTypeDef hal;

    if ((len == 0U) || (len > 4U))
    {
        return ERROR_INVALID_PARAM;
    }

    if (!g_powered)
    {
        return ERROR_NOT_INITIALIZED;
    }

    lan937x_build_cmd(tx, op, addr);

    if (op == LAN937X_SPI_OP_WRITE)
    {
        for (uint8_t i = 0; i < len; i++)
        {
            tx[4U + i] = data[i];
        }
    }

    lan937x_cs(true);
    hal = HAL_SPI_TransmitReceive(ETH_SW_SPI_HANDLE, tx, rx, (uint16_t)(4U + len),
                                  LAN937X_SPI_TIMEOUT_MS);
    lan937x_cs(false);

    if (hal != HAL_OK)
    {
        return (hal == HAL_TIMEOUT) ? ERROR_TIMEOUT : ERROR_COMMUNICATION;
    }

    if (op == LAN937X_SPI_OP_READ)
    {
        for (uint8_t i = 0; i < len; i++)
        {
            data[i] = rx[4U + i];
        }
    }

    return OK;
}

status_t eth_drv_lan937x_read8(uint32_t addr, uint8_t *value)
{
    return lan937x_xfer(LAN937X_SPI_OP_READ, addr, value, 1U);
}

status_t eth_drv_lan937x_read16(uint32_t addr, uint16_t *value)
{
    uint8_t b[2];
    status_t st = lan937x_xfer(LAN937X_SPI_OP_READ, addr, b, 2U);

    if (st == OK)
    {
        *value = (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
    }
    return st;
}

status_t eth_drv_lan937x_read32(uint32_t addr, uint32_t *value)
{
    uint8_t b[4];
    status_t st = lan937x_xfer(LAN937X_SPI_OP_READ, addr, b, 4U);

    if (st == OK)
    {
        *value = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
                 ((uint32_t)b[2] << 8)  | (uint32_t)b[3];
    }
    return st;
}

status_t eth_drv_lan937x_write8(uint32_t addr, uint8_t value)
{
    return lan937x_xfer(LAN937X_SPI_OP_WRITE, addr, &value, 1U);
}

status_t eth_drv_lan937x_write16(uint32_t addr, uint16_t value)
{
    uint8_t b[2] = { (uint8_t)(value >> 8), (uint8_t)value };
    return lan937x_xfer(LAN937X_SPI_OP_WRITE, addr, b, 2U);
}

status_t eth_drv_lan937x_write32(uint32_t addr, uint32_t value)
{
    uint8_t b[4] = { (uint8_t)(value >> 24), (uint8_t)(value >> 16),
                     (uint8_t)(value >> 8),  (uint8_t)value };
    return lan937x_xfer(LAN937X_SPI_OP_WRITE, addr, b, 4U);
}

static status_t lan937x_rmw8(uint32_t addr, uint8_t mask, uint8_t set)
{
    uint8_t v;
    status_t st = eth_drv_lan937x_read8(addr, &v);

    if (st != OK)
    {
        return st;
    }
    v = (uint8_t)((v & ~mask) | (set & mask));
    return eth_drv_lan937x_write8(addr, v);
}

static status_t lan937x_rmw16(uint32_t addr, uint16_t mask, uint16_t set)
{
    uint16_t v;
    status_t st = eth_drv_lan937x_read16(addr, &v);

    if (st != OK)
    {
        return st;
    }
    v = (uint16_t)((v & ~mask) | (set & mask));
    return eth_drv_lan937x_write16(addr, v);
}

/*============================================================================*/
/* Internal PHY access                                                        */
/*============================================================================*/

static bool lan937x_port_has_phy(uint8_t port)
{
    /* LAN9372: ports 1,2,3,7,8 = T1 PHY, port 4 = TX PHY, ports 5,6 = xMII */
    return (port >= 1U) && (port <= LAN937X_NUM_PORTS) &&
           (port != LAN937X_PORT_XMII_5) && (port != LAN937X_PORT_XMII_6);
}

static bool lan937x_port_is_t1(uint8_t port)
{
    return lan937x_port_has_phy(port) && (port != LAN937X_PORT_TX_4);
}

static status_t lan937x_vphy_wait_idle(void)
{
    uint32_t start = HAL_GetTick();
    uint16_t ctrl;
    status_t st;

    do
    {
        st = eth_drv_lan937x_read16(LAN937X_REG_VPHY_IND_CTRL__2, &ctrl);
        if (st != OK)
        {
            return st;
        }
        if ((ctrl & LAN937X_VPHY_IND_BUSY) == 0U)
        {
            return OK;
        }
    } while ((HAL_GetTick() - start) < LAN937X_VPHY_TIMEOUT_MS);

    return ERROR_TIMEOUT;
}

static status_t lan937x_vphy_set_addr(uint8_t port, uint8_t reg)
{
    uint16_t base = (port == LAN937X_PORT_TX_4) ? LAN937X_REG_PORT_TX_PHY_CTRL_BASE
                                                : LAN937X_REG_PORT_T1_PHY_CTRL_BASE;
    uint32_t addr = LAN937X_PORT_ADDR(port, base + ((uint32_t)reg << 2));

    return eth_drv_lan937x_write16(LAN937X_REG_VPHY_IND_ADDR__2, (uint16_t)addr);
}

status_t eth_drv_lan937x_phy_read(uint8_t port, uint8_t reg, uint16_t *value)
{
    status_t st;

    if (!lan937x_port_has_phy(port) || (value == NULL))
    {
        return ERROR_INVALID_PARAM;
    }

    st = lan937x_vphy_set_addr(port, reg);
    if (st == OK)
    {
        st = eth_drv_lan937x_write16(LAN937X_REG_VPHY_IND_CTRL__2, LAN937X_VPHY_IND_BUSY);
    }
    if (st == OK)
    {
        st = lan937x_vphy_wait_idle();
    }
    if (st == OK)
    {
        st = eth_drv_lan937x_read16(LAN937X_REG_VPHY_IND_DATA__2, value);
    }
    return st;
}

status_t eth_drv_lan937x_phy_write(uint8_t port, uint8_t reg, uint16_t value)
{
    status_t st;

    if (!lan937x_port_has_phy(port))
    {
        return ERROR_INVALID_PARAM;
    }

    st = lan937x_vphy_set_addr(port, reg);
    if (st == OK)
    {
        st = eth_drv_lan937x_write16(LAN937X_REG_VPHY_IND_DATA__2, value);
    }
    if (st == OK)
    {
        st = eth_drv_lan937x_write16(LAN937X_REG_VPHY_IND_CTRL__2,
                                     LAN937X_VPHY_IND_WRITE | LAN937X_VPHY_IND_BUSY);
    }
    if (st == OK)
    {
        st = lan937x_vphy_wait_idle();
    }
    return st;
}

/*============================================================================*/
/* Power / reset                                                              */
/*============================================================================*/

/*
 * Configure the switch control pins here rather than relying on CubeMX, so the
 * driver works regardless of what the .ioc assigns to them. Output levels are
 * latched before the pins become outputs so they never glitch.
 *
 * Every MCU-driven input of the switch is held LOW while it is unpowered:
 * "Do not drive input signals without power supplied to the device"
 * (DS00003110G section 5.6.4). CS is only raised once the rails are up.
 */
static void lan937x_gpio_init(void)
{
    GPIO_InitTypeDef init = {0};

    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();

    HAL_GPIO_WritePin(ETH_SW_CS_GPIO_Port, ETH_SW_CS_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ETH_SW_RESET_GPIO_Port, ETH_SW_RESET_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ETH_SW_3V3_EN_GPIO_Port, ETH_SW_3V3_EN_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ETH_SW_1V1_EN_GPIO_Port, ETH_SW_1V1_EN_Pin, GPIO_PIN_RESET);

    init.Mode  = GPIO_MODE_OUTPUT_PP;
    init.Pull  = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_LOW;

    init.Pin = ETH_SW_CS_Pin;
    HAL_GPIO_Init(ETH_SW_CS_GPIO_Port, &init);
    init.Pin = ETH_SW_RESET_Pin;
    HAL_GPIO_Init(ETH_SW_RESET_GPIO_Port, &init);
    init.Pin = ETH_SW_3V3_EN_Pin;
    HAL_GPIO_Init(ETH_SW_3V3_EN_GPIO_Port, &init);
    init.Pin = ETH_SW_1V1_EN_Pin;
    HAL_GPIO_Init(ETH_SW_1V1_EN_GPIO_Port, &init);
}

status_t eth_drv_lan937x_power_up(void)
{
    uint32_t start;
    uint32_t id = 0;
    status_t st = ERROR_TIMEOUT;

    /* Pins as outputs; reset asserted, CS low while unpowered */
    lan937x_gpio_init();

    /*
     * Both rails together: there is no sequencing requirement, but every
     * supply must reach its operating level within tpon = 5 ms
     * (DS00003110G Table 5-14).
     */
    HAL_GPIO_WritePin(ETH_SW_3V3_EN_GPIO_Port, ETH_SW_3V3_EN_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(ETH_SW_1V1_EN_GPIO_Port, ETH_SW_1V1_EN_Pin, GPIO_PIN_SET);
    lan937x_sleep_ms(LAN937X_SUPPLY_SETTLE_MS);

    /* Powered: deselect, then release reset (straps latch on the rising edge) */
    lan937x_cs(false);
    HAL_GPIO_WritePin(ETH_SW_RESET_GPIO_Port, ETH_SW_RESET_Pin, GPIO_PIN_SET);
    g_powered = true;

    /* Poll the chip ID until the SPI interface answers */
    start = HAL_GetTick();
    do
    {
        lan937x_sleep_ms(5U);
        if ((eth_drv_lan937x_read32(LAN937X_REG_CHIP_ID__4, &id) == OK) &&
            ((id & LAN937X_CHIP_ID_MASK) == LAN937X_CHIP_ID_LAN9372))
        {
            st = OK;
            break;
        }
    } while ((HAL_GetTick() - start) < LAN937X_POR_TIMEOUT_MS);

    g_info.chip_id  = id & LAN937X_CHIP_ID_MASK;
    g_info.chip_rev = (uint8_t)((id & LAN937X_CHIP_REV_MASK) >> LAN937X_CHIP_REV_SHIFT);

    if (st != OK)
    {
        /* Either no SPI response (0x00000000 / 0xFFFFFFFF) or the wrong part */
        return (id == 0U || id == 0xFFFFFFFFUL) ? ERROR_COMMUNICATION : ERROR_NOT_SUPPORTED;
    }

    (void)eth_drv_lan937x_read32(LAN937X_REG_SW_CFG_STRAP_VAL__4, &g_info.strap_val);

    return OK;
}

void eth_drv_lan937x_power_down(void)
{
    /* Drive every switch input low before its supplies go away */
    HAL_GPIO_WritePin(ETH_SW_CS_GPIO_Port, ETH_SW_CS_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ETH_SW_RESET_GPIO_Port, ETH_SW_RESET_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ETH_SW_1V1_EN_GPIO_Port, ETH_SW_1V1_EN_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ETH_SW_3V3_EN_GPIO_Port, ETH_SW_3V3_EN_Pin, GPIO_PIN_RESET);
    g_powered = false;
}

/*============================================================================*/
/* Configuration                                                              */
/*============================================================================*/

status_t eth_drv_lan937x_configure(void)
{
    status_t st;
    uint8_t xmii0;
    uint8_t xmii1;

    /* Unlock internal PHY register access and route it through the SPI
     * indirect path (avoids a clock-domain-crossing erratum on direct access). */
    st = lan937x_rmw8(LAN937X_REG_GLOBAL_CTRL_0, LAN937X_SW_PHY_REG_BLOCK, 0U);
    if (st != OK) return st;

    st = lan937x_rmw16(LAN937X_REG_VPHY_SPECIAL_CTRL__2,
                       LAN937X_VPHY_SPI_INDIRECT_ENABLE | LAN937X_VPHY_MDIO_INTERNAL_ENABLE,
                       LAN937X_VPHY_SPI_INDIRECT_ENABLE);
    if (st != OK) return st;

    /* CLK125 / CLKO_25M are unused (their pins are only cascade straps) and are
     * enabled by default - stop them toggling into the strap resistors. */
    st = lan937x_rmw8(LAN937X_REG_GLB_OUT_CLK_CTL,
                      LAN937X_CLK125_DISABLE | LAN937X_CLK25_DISABLE,
                      LAN937X_CLK125_DISABLE | LAN937X_CLK25_DISABLE);
    if (st != OK) return st;

    /*
     * Host port (6): RMII Clock mode (switch drives the 50 MHz REFCLK on
     * REFCLKO_1, which the STM32 ETH MAC requires), 100 Mbit/s full duplex,
     * no tail tag. The straps should already select this; it is enforced here
     * so the link does not depend on strap resistors. The strapped register
     * values are kept in g_info for diagnostics.
     */
    st = eth_drv_lan937x_get_host_xmii(&xmii0, &xmii1);
    if (st != OK) return st;
    g_info.host_port_xmii_ctrl_0_strap = xmii0;
    g_info.host_port_xmii_ctrl_1_strap = xmii1;

    st = lan937x_rmw8(LAN937X_PORT_ADDR(LAN937X_HOST_PORT, LAN937X_REG_PORT_XMII_CTRL_1),
                      LAN937X_PORT_MII_SEL_MASK | LAN937X_PORT_RMII_REFCLK_IN | LAN937X_PORT_SPEED_10_100,
                      LAN937X_PORT_RMII_SEL | LAN937X_PORT_SPEED_10_100);
    if (st != OK) return st;

    st = lan937x_rmw8(LAN937X_PORT_ADDR(LAN937X_HOST_PORT, LAN937X_REG_PORT_XMII_CTRL_0),
                      LAN937X_PORT_MII_FULL_DUPLEX | LAN937X_PORT_MII_100MBIT,
                      LAN937X_PORT_MII_FULL_DUPLEX | LAN937X_PORT_MII_100MBIT);
    if (st != OK) return st;

    st = lan937x_rmw8(LAN937X_PORT_ADDR(LAN937X_HOST_PORT, LAN937X_REG_PORT_CTRL_0),
                      LAN937X_PORT_TAIL_TAG_ENABLE, 0U);
    if (st != OK) return st;

    /*
     * Port 5 (second xMII) is unused. Its pins are strapped RGMII by default,
     * where it drives a receive clock output (DS Table 3-4). The datasheet has
     * no RGMII port power-down register, so quiesce it instead: RMII Normal
     * mode (REFCLK is then an input and no clock is driven out) at 10/100.
     */
    st = lan937x_rmw8(LAN937X_PORT_ADDR(LAN937X_PORT_XMII_5, LAN937X_REG_PORT_XMII_CTRL_1),
                      LAN937X_PORT_MII_SEL_MASK | LAN937X_PORT_RMII_REFCLK_IN | LAN937X_PORT_SPEED_10_100,
                      LAN937X_PORT_RMII_SEL | LAN937X_PORT_RMII_REFCLK_IN | LAN937X_PORT_SPEED_10_100);
    if (st != OK) return st;

    /* Forwarding state (TX/RX enabled, learning on) for every port except the
     * unused port 5, which is blocked so nothing is ever transmitted on it. */
    for (uint8_t port = 1U; port <= LAN937X_NUM_PORTS; port++)
    {
        uint8_t state = (port == LAN937X_PORT_XMII_5)
                      ? LAN937X_PORT_LEARN_DISABLE
                      : (uint8_t)(LAN937X_PORT_TX_ENABLE | LAN937X_PORT_RX_ENABLE);

        st = lan937x_rmw8(LAN937X_PORT_ADDR(port, LAN937X_REG_PORT_MSTP_STATE),
                          LAN937X_PORT_TX_ENABLE | LAN937X_PORT_RX_ENABLE | LAN937X_PORT_LEARN_DISABLE,
                          state);
        if (st != OK) return st;
    }

    /* Start the switch fabric */
    return lan937x_rmw8(LAN937X_REG_SW_OPERATION, LAN937X_SW_START, LAN937X_SW_START);
}

status_t eth_drv_lan937x_get_host_xmii(uint8_t *ctrl_0, uint8_t *ctrl_1)
{
    status_t st;

    if ((ctrl_0 == NULL) || (ctrl_1 == NULL))
    {
        return ERROR_INVALID_PARAM;
    }
    st = eth_drv_lan937x_read8(LAN937X_PORT_ADDR(LAN937X_HOST_PORT, LAN937X_REG_PORT_XMII_CTRL_0), ctrl_0);
    if (st != OK) return st;
    return eth_drv_lan937x_read8(LAN937X_PORT_ADDR(LAN937X_HOST_PORT, LAN937X_REG_PORT_XMII_CTRL_1), ctrl_1);
}

status_t eth_drv_lan937x_set_t1_role(uint8_t port, bool master)
{
    status_t st;
    uint16_t ctrl;
    uint16_t want;

    if (!lan937x_port_is_t1(port))
    {
        return ERROR_INVALID_PARAM;
    }

    st = eth_drv_lan937x_phy_read(port, LAN937X_PHY_CTRL1000, &ctrl);
    if (st != OK) return st;

    want = master ? (uint16_t)(ctrl | LAN937X_PHY_CTRL1000_AS_MASTER)
                  : (uint16_t)(ctrl & ~LAN937X_PHY_CTRL1000_AS_MASTER);

    if (want == ctrl)
    {
        return OK;
    }

    st = eth_drv_lan937x_phy_write(port, LAN937X_PHY_CTRL1000, want);
    if (st != OK) return st;

    /*
     * Restart link training in the new role. A power-down pulse is used rather
     * than a BMCR soft reset so the PHY keeps the auto-init (T1_PHY_PWR_DN strap)
     * DSP settings and the role we just wrote.
     */
    st = eth_drv_lan937x_phy_read(port, LAN937X_PHY_BMCR, &ctrl);
    if (st != OK) return st;

    st = eth_drv_lan937x_phy_write(port, LAN937X_PHY_BMCR, ctrl | LAN937X_PHY_BMCR_POWER_DOWN);
    if (st != OK) return st;

    lan937x_sleep_ms(LAN937X_T1_PWRDN_HOLD_MS);

    return eth_drv_lan937x_phy_write(port, LAN937X_PHY_BMCR,
                                     (uint16_t)(ctrl & ~LAN937X_PHY_BMCR_POWER_DOWN));
}

bool eth_drv_lan937x_port_link_up(uint8_t port)
{
    uint16_t v;

    if (lan937x_port_is_t1(port))
    {
        return (eth_drv_lan937x_phy_read(port, LAN937X_PHY_T1_MODE_STAT, &v) == OK) &&
               ((v & LAN937X_PHY_T1_LINK_UP) != 0U);
    }

    if (port == LAN937X_PORT_TX_4)
    {
        /* BMSR link bit is latched-low: read twice for the current state */
        (void)eth_drv_lan937x_phy_read(port, LAN937X_PHY_BMSR, &v);
        return (eth_drv_lan937x_phy_read(port, LAN937X_PHY_BMSR, &v) == OK) &&
               ((v & LAN937X_PHY_BMSR_LINK_STATUS) != 0U);
    }

    return false;
}

bool eth_drv_lan937x_t1_is_master(uint8_t port)
{
    uint16_t v;

    return lan937x_port_is_t1(port) &&
           (eth_drv_lan937x_phy_read(port, LAN937X_PHY_STAT1000, &v) == OK) &&
           ((v & LAN937X_PHY_STAT1000_MS_RESOLVED) != 0U);
}

status_t eth_drv_lan937x_read_mib(uint8_t port, uint8_t index, uint64_t *value)
{
    uint32_t ctl = 0U;
    uint32_t data = 0U;
    uint32_t start;
    status_t st;

    if ((port < 1U) || (port > LAN937X_NUM_PORTS) || (value == NULL))
    {
        return ERROR_INVALID_PARAM;
    }

    st = eth_drv_lan937x_write32(LAN937X_PORT_ADDR(port, LAN937X_REG_PORT_MIB_CTL_STS__4),
                                 ((uint32_t)index << LAN937X_MIB_INDEX_SHIFT) | LAN937X_MIB_READ_ENABLE);
    if (st != OK) return st;

    start = HAL_GetTick();
    do
    {
        st = eth_drv_lan937x_read32(LAN937X_PORT_ADDR(port, LAN937X_REG_PORT_MIB_CTL_STS__4), &ctl);
        if (st != OK) return st;
        if ((ctl & LAN937X_MIB_READ_ENABLE) == 0U)
        {
            break;
        }
    } while ((HAL_GetTick() - start) < LAN937X_VPHY_TIMEOUT_MS);

    if ((ctl & LAN937X_MIB_READ_ENABLE) != 0U)
    {
        return ERROR_TIMEOUT;
    }

    st = eth_drv_lan937x_read32(LAN937X_PORT_ADDR(port, LAN937X_REG_PORT_MIB_DATA__4), &data);
    if (st != OK) return st;

    *value = ((uint64_t)(ctl & LAN937X_MIB_VALUE_HI_MASK) << 32) | data;
    return OK;
}

status_t eth_drv_lan937x_accumulate_counters(uint8_t port, lan937x_port_counters_t *acc)
{
    static const uint8_t k_idx[] = {
        LAN937X_MIB_RX_BROADCAST, LAN937X_MIB_RX_MULTICAST, LAN937X_MIB_RX_UNICAST,
        LAN937X_MIB_RX_CRC_ERR, LAN937X_MIB_RX_SYMBOL_ERR, LAN937X_MIB_RX_DROP,
        LAN937X_MIB_TX_BROADCAST, LAN937X_MIB_TX_MULTICAST, LAN937X_MIB_TX_UNICAST,
        LAN937X_MIB_TX_DROP
    };
    uint64_t v[sizeof(k_idx)];

    if (acc == NULL)
    {
        return ERROR_INVALID_PARAM;
    }

    for (uint32_t i = 0; i < sizeof(k_idx); i++)
    {
        status_t st = eth_drv_lan937x_read_mib(port, k_idx[i], &v[i]);
        if (st != OK) return st;
    }

    acc->rx_good       += (uint32_t)(v[0] + v[1] + v[2]);
    acc->rx_crc_err    += (uint32_t)v[3];
    acc->rx_symbol_err += (uint32_t)v[4];
    acc->rx_drop       += (uint32_t)v[5];
    acc->tx_good       += (uint32_t)(v[6] + v[7] + v[8]);
    acc->tx_drop       += (uint32_t)v[9];
    return OK;
}

const lan937x_info_t *eth_drv_lan937x_get_info(void)
{
    return &g_info;
}
