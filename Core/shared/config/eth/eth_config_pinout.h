#ifndef CONFIG_ETH_CONFIG_PINOUT_H_
#define CONFIG_ETH_CONFIG_PINOUT_H_

/*
 * Ethernet pinout (schematic sheet "I/O - Ethernet", U8 = LAN9372T-I/ZMX).
 *
 * Shared by the front and rear controllers - both use the same zonal
 * controller PCB.
 *
 * NOTE: RMII signals are crossed over for MAC-to-MAC operation:
 *   switch TXD -> MCU RXD, switch RXD <- MCU TXD,
 *   switch TXEN -> MCU CRS_DV, switch CRS_DV <- MCU TX_EN.
 */

#include "stm32h7xx_hal.h"

/*============================================================================*/
/* Switch management interface (SPI2)                                         */
/*============================================================================*/

extern SPI_HandleTypeDef hspi2;

#define ETH_SW_SPI_HANDLE              (&hspi2)

/* ETHSW_CS_N - active low */
#define ETH_SW_CS_GPIO_Port            GPIOH
#define ETH_SW_CS_Pin                  GPIO_PIN_7

/* ETHSW_RESET_N - active low */
#define ETH_SW_RESET_GPIO_Port         GPIOH
#define ETH_SW_RESET_Pin               GPIO_PIN_8

/* Switch supply enables - active high */
#define ETH_SW_3V3_EN_GPIO_Port        GPIOG
#define ETH_SW_3V3_EN_Pin              GPIO_PIN_2

#define ETH_SW_1V1_EN_GPIO_Port        GPIOI
#define ETH_SW_1V1_EN_Pin              GPIO_PIN_15

/*============================================================================*/
/* RMII interface (ETH1 MAC <-> switch port 6), all AF11                      */
/*============================================================================*/

#define ETH_RMII_REF_CLK_GPIO_Port     GPIOA    /* RMII_P6_REFCLK  (50 MHz from switch) */
#define ETH_RMII_REF_CLK_Pin           GPIO_PIN_1

#define ETH_RMII_CRS_DV_GPIO_Port      GPIOA    /* RMII_P6_TXEN */
#define ETH_RMII_CRS_DV_Pin            GPIO_PIN_7

#define ETH_RMII_RXD0_GPIO_Port        GPIOC    /* RMII_P6_TXD_0 */
#define ETH_RMII_RXD0_Pin              GPIO_PIN_4

#define ETH_RMII_RXD1_GPIO_Port        GPIOC    /* RMII_P6_TXD_1 */
#define ETH_RMII_RXD1_Pin              GPIO_PIN_5

#define ETH_RMII_TX_EN_GPIO_Port       GPIOB    /* RMII_P6_CRS_DV */
#define ETH_RMII_TX_EN_Pin             GPIO_PIN_11

#define ETH_RMII_TXD0_GPIO_Port        GPIOG    /* RMII_P6_RXD_0 */
#define ETH_RMII_TXD0_Pin              GPIO_PIN_13

#define ETH_RMII_TXD1_GPIO_Port        GPIOG    /* RMII_P6_RXD_1 */
#define ETH_RMII_TXD1_Pin              GPIO_PIN_14

/* ETH interrupt priority - must be numerically >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY (5) */
#define ETH_IRQ_PRIORITY               6

#endif /* CONFIG_ETH_CONFIG_PINOUT_H_ */
