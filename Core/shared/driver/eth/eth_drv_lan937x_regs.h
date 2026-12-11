#ifndef DRIVER_ETH_DRV_LAN937X_REGS_H_
#define DRIVER_ETH_DRV_LAN937X_REGS_H_

/*
 * Microchip LAN937x (LAN9372) register definitions used by eth_drv_lan937x.
 *
 * Source: LAN937x Register Definitions (AN4005, DS00004005A) and the
 * LAN9372/3/4 datasheet (DS00003110G), cross-checked against the upstream
 * Linux DSA driver (drivers/net/dsa/microchip).
 */

/*============================================================================*/
/* SPI command framing                                                        */
/*============================================================================*/
/* 32-bit command, MSB first: [31:29] opcode, [28:5] 24-bit address, [4:0] turnaround */
#define LAN937X_SPI_OP_READ                 (0x3UL)
#define LAN937X_SPI_OP_WRITE                (0x2UL)
#define LAN937X_SPI_OP_SHIFT                (29U)
#define LAN937X_SPI_ADDR_SHIFT              (5U)
#define LAN937X_SPI_ADDR_MASK               (0x00FFFFFFUL)

/* Per-port register block: port is 1-based datasheet numbering (1..8) */
#define LAN937X_PORT_ADDR(port, reg)        ((uint32_t)(reg) | ((uint32_t)(port) << 12))

/*============================================================================*/
/* Global registers                                                           */
/*============================================================================*/
#define LAN937X_REG_CHIP_ID__4              0x0000U
#define LAN937X_CHIP_ID_MASK                0x00FFFF00UL
#define LAN937X_CHIP_ID_LAN9372             0x00937200UL
#define LAN937X_CHIP_REV_MASK               0x000000F0UL
#define LAN937X_CHIP_REV_SHIFT              4U

#define LAN937X_REG_GLOBAL_CTRL_0           0x0007U
#define LAN937X_SW_PHY_REG_BLOCK            (1U << 7)

#define LAN937X_REG_SW_INT_STATUS__4        0x0010U
#define LAN937X_REG_SW_INT_MASK__4          0x0014U
#define LAN937X_POR_READY_INT               (1UL << 25)

#define LAN937X_REG_GLB_OUT_CLK_CTL         0x0103U     /* AN4005 Table 42 */
#define LAN937X_CLK125_DISABLE              (1U << 1)   /* 1 = CLK125 output disabled */
#define LAN937X_CLK25_DISABLE               (1U << 0)   /* 1 = CLKO_25M output disabled */

/* Latched configuration straps (AN4005 Table 68: base 0x0200, offset 0x10) */
#define LAN937X_REG_SW_CFG_STRAP_VAL__4     0x0210U
#define LAN937X_STRAP_T1_PHY_PWR_DN         (1UL << 16)
#define LAN937X_STRAP_CASCADE_ID            (1UL << 15)
#define LAN937X_STRAP_CASCADE_EN            (1UL << 14)
#define LAN937X_STRAP_RGMII2_MODE_SHIFT     12U         /* 2 bits */
#define LAN937X_STRAP_RGMII1_MODE_SHIFT     10U         /* 2 bits: 00 RGMII, 01 RMII, 1x MII */
#define LAN937X_STRAP_MII2_MAC_MODE         (1UL << 9)
#define LAN937X_STRAP_MII1_MAC_MODE         (1UL << 8)
#define LAN937X_STRAP_RGMII2_SPD_SEL        (1UL << 7)
#define LAN937X_STRAP_RGMII1_SPD_SEL        (1UL << 6)
#define LAN937X_STRAP_IBA_DIS               (1UL << 3)
#define LAN937X_STRAP_MDIO_EN               (1UL << 2)
#define LAN937X_STRAP_SW_EN                 (1UL << 1)
#define LAN937X_STRAP_VPHY_ADD              (1UL << 0)

#define LAN937X_REG_SW_OPERATION            0x0300U
#define LAN937X_SW_RESET                    (1U << 1)
#define LAN937X_SW_START                    (1U << 0)

#define LAN937X_REG_SW_MAC_CTRL_1           0x0331U
#define LAN937X_MULTICAST_STORM_DISABLE     (1U << 6)

/* Indirect access to internal PHY registers ("VPHY") */
#define LAN937X_REG_VPHY_IND_ADDR__2        0x075CU
#define LAN937X_REG_VPHY_IND_DATA__2        0x0760U
#define LAN937X_REG_VPHY_IND_CTRL__2        0x0768U
#define LAN937X_VPHY_IND_WRITE              (1U << 1)
#define LAN937X_VPHY_IND_BUSY               (1U << 0)

#define LAN937X_REG_VPHY_SPECIAL_CTRL__2    0x077CU
#define LAN937X_VPHY_MDIO_INTERNAL_ENABLE   (1U << 13)
#define LAN937X_VPHY_SPI_INDIRECT_ENABLE    (1U << 12)

/*============================================================================*/
/* Port registers (use with LAN937X_PORT_ADDR)                                */
/*============================================================================*/
#define LAN937X_REG_PORT_CTRL_0             0x0020U
#define LAN937X_PORT_TAIL_TAG_ENABLE        (1U << 2)

/* Internal PHY register window: PHY reg N lives at base + (N << 2) */
#define LAN937X_REG_PORT_T1_PHY_CTRL_BASE   0x0100U
#define LAN937X_REG_PORT_TX_PHY_CTRL_BASE   0x0280U

/* xMII (ports 5/6 only) */
#define LAN937X_REG_PORT_XMII_CTRL_0        0x0300U
#define LAN937X_PORT_MII_FULL_DUPLEX        (1U << 6)
#define LAN937X_PORT_MII_TX_FLOW_CTRL       (1U << 5)
#define LAN937X_PORT_MII_100MBIT            (1U << 4)
#define LAN937X_PORT_MII_RX_FLOW_CTRL       (1U << 3)

/* AN4005 Table 356. Bit 7 is RESERVED on LAN937x - never write it. */
#define LAN937X_REG_PORT_XMII_CTRL_1        0x0301U
#define LAN937X_PORT_SPEED_10_100           (1U << 6)   /* must be 1 for MII/RMII */
#define LAN937X_PORT_RMII_REFCLK_IN         (1U << 2)   /* RMII: 1 = Normal mode, REFCLK input on RXC;
                                                           0 = Clock mode, 50 MHz REFCLK generated on TXC */
#define LAN937X_PORT_MII_SEL_MASK           (0x3U)
#define LAN937X_PORT_RGMII_SEL              (0x0U)
#define LAN937X_PORT_RMII_SEL               (0x1U)
#define LAN937X_PORT_GMII_SEL               (0x2U)
#define LAN937X_PORT_MII_SEL                (0x3U)

#define LAN937X_REG_PORT_MAC_CTRL_1         0x0401U
#define LAN937X_PORT_BACK_PRESSURE          (1U << 3)

/* Per-port MIB counters, indirect access (AN4005 Table 384/385, DS Table 4-4).
 * Counters are clear-on-read. */
#define LAN937X_REG_PORT_MIB_CTL_STS__4     0x0500U
#define LAN937X_MIB_COUNT_VALID             (1UL << 30)
#define LAN937X_MIB_READ_ENABLE             (1UL << 25)
#define LAN937X_MIB_INDEX_SHIFT             16U
#define LAN937X_MIB_VALUE_HI_MASK           0xFUL       /* counter bits [35:32] */
#define LAN937X_REG_PORT_MIB_DATA__4        0x0504U

#define LAN937X_MIB_RX_SYMBOL_ERR           0x05U
#define LAN937X_MIB_RX_CRC_ERR              0x06U
#define LAN937X_MIB_RX_BROADCAST            0x0AU
#define LAN937X_MIB_RX_MULTICAST            0x0BU
#define LAN937X_MIB_RX_UNICAST              0x0CU
#define LAN937X_MIB_TX_BROADCAST            0x18U
#define LAN937X_MIB_TX_MULTICAST            0x19U
#define LAN937X_MIB_TX_UNICAST              0x1AU
#define LAN937X_MIB_RX_DROP                 0x82U
#define LAN937X_MIB_TX_DROP                 0x83U

#define LAN937X_REG_PORT_VLAN_MEMBERSHIP__4 0x0A04U

#define LAN937X_REG_PORT_MSTP_STATE         0x0B04U
#define LAN937X_PORT_TX_ENABLE              (1U << 2)
#define LAN937X_PORT_RX_ENABLE              (1U << 1)
#define LAN937X_PORT_LEARN_DISABLE          (1U << 0)

/*============================================================================*/
/* Internal 100BASE-T1 PHY registers (IEEE clause 22 layout)                  */
/*============================================================================*/
#define LAN937X_PHY_BMCR                    0x00U
#define LAN937X_PHY_BMCR_RESET              (1U << 15)
#define LAN937X_PHY_BMCR_POWER_DOWN         (1U << 11)

#define LAN937X_PHY_BMSR                    0x01U
#define LAN937X_PHY_BMSR_LINK_STATUS        (1U << 2)   /* latched low */

#define LAN937X_PHY_ID1                     0x02U
#define LAN937X_PHY_ID2                     0x03U
#define LAN937X_T1_PHY_ID                   0x0007C180UL /* ID1:ID2, revision bits masked */
#define LAN937X_PHY_ID_MASK                 0xFFFFFFF0UL

/* Master/slave configuration (same bits as 1000BASE-T CTRL1000/STAT1000) */
#define LAN937X_PHY_CTRL1000                0x09U
#define LAN937X_PHY_CTRL1000_AS_MASTER      (1U << 11)

#define LAN937X_PHY_STAT1000                0x0AU
#define LAN937X_PHY_STAT1000_MS_RESOLVED    (1U << 14)  /* 1 = resolved as MASTER */

#define LAN937X_PHY_T1_MODE_STAT            0x11U
#define LAN937X_PHY_T1_LINK_UP              (1U << 0)

#endif /* DRIVER_ETH_DRV_LAN937X_REGS_H_ */
