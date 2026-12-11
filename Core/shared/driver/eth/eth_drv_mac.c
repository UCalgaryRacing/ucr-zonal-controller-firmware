#include "eth_drv_mac.h"
#include "eth_config_pinout.h"

#include <string.h>

/*============================================================================*/
/* DMA descriptor layout (STM32H7 / Synopsys DWC EQoS)                        */
/*============================================================================*/

/* TX descriptor - read format */
#define TDES2_IOC               (1UL << 31)
#define TDES2_B1L_MASK          (0x3FFFUL)
#define TDES3_OWN               (1UL << 31)
#define TDES3_FD                (1UL << 29)
#define TDES3_LD                (1UL << 28)
#define TDES3_FL_MASK           (0x7FFFUL)
/* TX descriptor - write-back format */
#define TDES3_WB_ES             (1UL << 15)

/* RX descriptor - read format */
#define RDES3_OWN               (1UL << 31)
#define RDES3_IOC               (1UL << 30)
#define RDES3_BUF1V             (1UL << 24)
/* RX descriptor - write-back format */
#define RDES3_WB_CTXT           (1UL << 30)
#define RDES3_WB_FD             (1UL << 29)
#define RDES3_WB_LD             (1UL << 28)
#define RDES3_WB_ES             (1UL << 15)
#define RDES3_WB_PL_MASK        (0x7FFFUL)

#define ETH_MAC_TX_DESC_CNT         4U
#define ETH_MAC_RX_DESC_CNT         8U
#define ETH_MAC_BUF_SIZE            1536U   /* >= 1522 (VLAN frame), multiple of 32 */

#define ETH_MAC_SWR_TIMEOUT_MS      100U

/*
 * Each descriptor is padded to one 32-byte cache line so cache maintenance on
 * one descriptor can never clobber a neighbour. The DMA is told to skip the
 * 16 bytes of padding via DMACCR.DSL.
 *
 * DSL counts in units of the ETH DMA master bus width, which is 32 bits on
 * the STM32H7 (ST's HAL uses 24-byte descriptors with DSL = 2 for the same
 * reason). Getting this wrong makes the DMA walk the ring with the wrong
 * stride: it finds a non-owned "descriptor" in the padding and stalls after
 * the first frame.
 */
typedef struct
{
    volatile uint32_t des0;
    volatile uint32_t des1;
    volatile uint32_t des2;
    volatile uint32_t des3;
    uint32_t pad[4];
} eth_dma_desc_t;

#define ETH_MAC_DESC_SKIP_WORDS     ((sizeof(eth_dma_desc_t) - 16U) / 4U)

_Static_assert(sizeof(eth_dma_desc_t) == 32U, "ETH descriptor must be one 32-byte cache line");
_Static_assert(ETH_MAC_DESC_SKIP_WORDS == 4U, "DSL must skip the 16 padding bytes (4 x 32-bit words)");

/*
 * DMA-visible memory. The ETH DMA cannot reach DTCM; with the current linker
 * script .bss lives in AXI SRAM (RAM_D1, 0x24000000) which is fine. If the
 * D-cache is ever enabled the code below performs the required maintenance.
 */
static eth_dma_desc_t g_tx_desc[ETH_MAC_TX_DESC_CNT] __attribute__((aligned(32)));
static eth_dma_desc_t g_rx_desc[ETH_MAC_RX_DESC_CNT] __attribute__((aligned(32)));
static uint8_t g_tx_buf[ETH_MAC_TX_DESC_CNT][ETH_MAC_BUF_SIZE] __attribute__((aligned(32)));
static uint8_t g_rx_buf[ETH_MAC_RX_DESC_CNT][ETH_MAC_BUF_SIZE] __attribute__((aligned(32)));

static uint32_t g_tx_head;               /* next TX descriptor to fill */
static uint32_t g_rx_idx;                /* next RX descriptor to inspect */
static bool g_tx_used[ETH_MAC_TX_DESC_CNT];  /* descriptor handed to DMA at least once */

static uint8_t g_mac_addr[ETH_MAC_ADDR_LEN];
static eth_mac_rx_notify_t g_rx_notify;
static eth_mac_stats_t g_stats;
static bool g_initialised = false;

/*============================================================================*/
/* Cache helpers                                                              */
/*============================================================================*/

static inline bool dcache_enabled(void)
{
    return (SCB->CCR & SCB_CCR_DC_Msk) != 0U;
}

static inline void dcache_clean(const void *addr, uint32_t len)
{
    if (dcache_enabled())
    {
        SCB_CleanDCache_by_Addr((uint32_t *)((uint32_t)addr & ~31UL), (int32_t)(len + 32U));
    }
}

static inline void dcache_invalidate(const void *addr, uint32_t len)
{
    if (dcache_enabled())
    {
        SCB_InvalidateDCache_by_Addr((uint32_t *)((uint32_t)addr & ~31UL), (int32_t)(len + 32U));
    }
}

/*============================================================================*/
/* Low level init                                                             */
/*============================================================================*/

static void eth_gpio_af(GPIO_TypeDef *port, uint32_t pin)
{
    GPIO_InitTypeDef init = {0};

    init.Pin       = pin;
    init.Mode      = GPIO_MODE_AF_PP;
    init.Pull      = GPIO_NOPULL;
    init.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    init.Alternate = GPIO_AF11_ETH;
    HAL_GPIO_Init(port, &init);
}

static void eth_msp_init(void)
{
    /* RMII must be selected while the MAC is held in reset */
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    HAL_SYSCFG_ETHInterfaceSelect(SYSCFG_ETH_RMII);
    (void)SYSCFG->PMCR;

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    eth_gpio_af(ETH_RMII_REF_CLK_GPIO_Port, ETH_RMII_REF_CLK_Pin);
    eth_gpio_af(ETH_RMII_CRS_DV_GPIO_Port,  ETH_RMII_CRS_DV_Pin);
    eth_gpio_af(ETH_RMII_RXD0_GPIO_Port,    ETH_RMII_RXD0_Pin);
    eth_gpio_af(ETH_RMII_RXD1_GPIO_Port,    ETH_RMII_RXD1_Pin);
    eth_gpio_af(ETH_RMII_TX_EN_GPIO_Port,   ETH_RMII_TX_EN_Pin);
    eth_gpio_af(ETH_RMII_TXD0_GPIO_Port,    ETH_RMII_TXD0_Pin);
    eth_gpio_af(ETH_RMII_TXD1_GPIO_Port,    ETH_RMII_TXD1_Pin);

    __HAL_RCC_ETH1MAC_FORCE_RESET();
    __HAL_RCC_ETH1MAC_CLK_ENABLE();
    __HAL_RCC_ETH1TX_CLK_ENABLE();
    __HAL_RCC_ETH1RX_CLK_ENABLE();
    __HAL_RCC_ETH1MAC_RELEASE_RESET();
}

/*
 * Count level changes on an input pin over a fixed window. The pin is put in
 * its ETH alternate function; IDR still reflects the input level. The switch's
 * 25 MHz crystal is independent of the MCU clock, so even a sample rate near
 * 50 MHz drifts across the waveform and sees edges.
 */
static uint32_t eth_pin_transitions(GPIO_TypeDef *port, uint32_t pin)
{
    uint32_t transitions = 0U;
    uint32_t prev;

    eth_gpio_af(port, pin);

    prev = port->IDR & pin;
    for (uint32_t i = 0; i < 20000U; i++)
    {
        uint32_t now = port->IDR & pin;
        if (now != prev)
        {
            transitions++;
            prev = now;
        }
    }
    return transitions;
}

uint32_t eth_drv_mac_ref_clk_transitions(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    return eth_pin_transitions(ETH_RMII_REF_CLK_GPIO_Port, ETH_RMII_REF_CLK_Pin);
}

void eth_drv_mac_sample_rmii_inputs(eth_mac_rmii_activity_t *act)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    act->ref_clk_pa1 = eth_pin_transitions(ETH_RMII_REF_CLK_GPIO_Port, ETH_RMII_REF_CLK_Pin);
    act->crs_dv_pa7  = eth_pin_transitions(ETH_RMII_CRS_DV_GPIO_Port,  ETH_RMII_CRS_DV_Pin);
    act->rxd0_pc4    = eth_pin_transitions(ETH_RMII_RXD0_GPIO_Port,    ETH_RMII_RXD0_Pin);
    act->rxd1_pc5    = eth_pin_transitions(ETH_RMII_RXD1_GPIO_Port,    ETH_RMII_RXD1_Pin);
}

static void eth_rx_desc_arm(uint32_t idx)
{
    eth_dma_desc_t *d = &g_rx_desc[idx];

    d->des0 = (uint32_t)&g_rx_buf[idx][0];
    d->des1 = 0U;
    d->des2 = 0U;
    __DSB();
    d->des3 = RDES3_OWN | RDES3_IOC | RDES3_BUF1V;
    __DSB();
    dcache_clean(d, sizeof(*d));
}

static void eth_desc_init(void)
{
    memset(g_tx_desc, 0, sizeof(g_tx_desc));
    memset(g_rx_desc, 0, sizeof(g_rx_desc));
    memset(g_tx_used, 0, sizeof(g_tx_used));
    g_tx_head = 0U;
    g_rx_idx  = 0U;

    dcache_clean(g_tx_desc, sizeof(g_tx_desc));
    dcache_invalidate(g_rx_buf, sizeof(g_rx_buf));

    for (uint32_t i = 0; i < ETH_MAC_RX_DESC_CNT; i++)
    {
        eth_rx_desc_arm(i);
    }

    ETH->DMACTDLAR = (uint32_t)&g_tx_desc[0];
    ETH->DMACTDRLR = ETH_MAC_TX_DESC_CNT - 1U;
    ETH->DMACTDTPR = (uint32_t)&g_tx_desc[0];   /* tail == head: nothing to send */

    ETH->DMACRDLAR = (uint32_t)&g_rx_desc[0];
    ETH->DMACRDRLR = ETH_MAC_RX_DESC_CNT - 1U;
    ETH->DMACRDTPR = (uint32_t)&g_rx_desc[ETH_MAC_RX_DESC_CNT - 1U];
}

status_t eth_drv_mac_init(const uint8_t mac_addr[ETH_MAC_ADDR_LEN], eth_mac_rx_notify_t rx_notify)
{
    uint32_t start;

    if (mac_addr == NULL)
    {
        return ERROR_INVALID_PARAM;
    }

    g_initialised = false;
    HAL_NVIC_DisableIRQ(ETH_IRQn);

    memcpy(g_mac_addr, mac_addr, ETH_MAC_ADDR_LEN);
    g_rx_notify = rx_notify;
    memset(&g_stats, 0, sizeof(g_stats));

    eth_msp_init();

    /* DMA software reset - needs the RMII REF_CLK from the switch to complete */
    ETH->DMAMR |= ETH_DMAMR_SWR;
    start = HAL_GetTick();
    while ((ETH->DMAMR & ETH_DMAMR_SWR) != 0U)
    {
        if ((HAL_GetTick() - start) > ETH_MAC_SWR_TIMEOUT_MS)
        {
            return ERROR_TIMEOUT;
        }
    }

    /* 1 us tick reference for the MAC (LPI / timers) */
    ETH->MAC1USTCR = (HAL_RCC_GetHCLKFreq() / 1000000U) - 1U;

    /* MAC: 100 Mbit/s, full duplex, strip pad/FCS on receive */
    ETH->MACCR = (ETH->MACCR & ~(ETH_MACCR_TE | ETH_MACCR_RE)) |
                 ETH_MACCR_FES | ETH_MACCR_DM | ETH_MACCR_ACS | ETH_MACCR_CST;

    /* Perfect unicast filter on our address + broadcast, multicast dropped */
    ETH->MACPFR = 0U;
    ETH->MACA0HR = ((uint32_t)mac_addr[5] << 8) | (uint32_t)mac_addr[4];
    ETH->MACA0LR = ((uint32_t)mac_addr[3] << 24) | ((uint32_t)mac_addr[2] << 16) |
                   ((uint32_t)mac_addr[1] << 8)  | (uint32_t)mac_addr[0];

    /* No MAC/MMC interrupts - only DMA interrupts are used */
    ETH->MACIER  = 0U;
    ETH->MMCRIMR = 0xFFFFFFFFUL;
    ETH->MMCTIMR = 0xFFFFFFFFUL;

    /* MTL: store-and-forward both directions */
    ETH->MTLTQOMR |= ETH_MTLTQOMR_TSF;
    ETH->MTLRQOMR |= ETH_MTLRQOMR_RSF;

    /* DMA bus mode: fixed burst, address-aligned beats */
    ETH->DMASBMR = ETH_DMASBMR_AAL | ETH_DMASBMR_FB;
    ETH->DMACCR  = (ETH_MAC_DESC_SKIP_WORDS << ETH_DMACCR_DSL_Pos) & ETH_DMACCR_DSL;
    ETH->DMACTCR = (32UL << ETH_DMACTCR_TPBL_Pos) & ETH_DMACTCR_TPBL;
    ETH->DMACRCR = ((32UL << ETH_DMACRCR_RPBL_Pos) & ETH_DMACRCR_RPBL) |
                   ((ETH_MAC_BUF_SIZE << ETH_DMACRCR_RBSZ_Pos) & ETH_DMACRCR_RBSZ);

    eth_desc_init();

    /* Interrupts: receive complete + abnormal (buffer unavailable, bus error) */
    ETH->DMACSR  = 0xFFFFFFFFUL;
    ETH->DMACIER = ETH_DMACIER_NIE | ETH_DMACIER_RIE |
                   ETH_DMACIER_AIE | ETH_DMACIER_RBUE | ETH_DMACIER_FBEE;
    HAL_NVIC_SetPriority(ETH_IRQn, ETH_IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(ETH_IRQn);

    /* Start */
    ETH->MACCR    |= ETH_MACCR_TE;
    ETH->MTLTQOMR |= ETH_MTLTQOMR_FTQ;
    ETH->DMACTCR  |= ETH_DMACTCR_ST;
    ETH->DMACRCR  |= ETH_DMACRCR_SR;
    ETH->DMACSR    = ETH_DMACSR_TPS | ETH_DMACSR_RPS;
    ETH->MACCR    |= ETH_MACCR_RE;

    g_initialised = true;
    return OK;
}

/*============================================================================*/
/* Data path                                                                  */
/*============================================================================*/

status_t eth_drv_mac_transmit(const uint8_t *frame, uint16_t len)
{
    eth_dma_desc_t *d;
    uint32_t idx;
    uint16_t tx_len;

    if (!g_initialised)
    {
        return ERROR_NOT_INITIALIZED;
    }
    if ((frame == NULL) || (len < ETH_HEADER_LEN) || (len > (ETH_MAX_FRAME_LEN - 4U)))
    {
        return ERROR_INVALID_PARAM;
    }

    idx = g_tx_head;
    d = &g_tx_desc[idx];
    dcache_invalidate(d, sizeof(*d));

    if ((d->des3 & TDES3_OWN) != 0U)
    {
        g_stats.tx_busy++;
        return ERROR_BUSY;
    }

    /* Collect the result of the previous use of this descriptor */
    if (g_tx_used[idx] && ((d->des3 & TDES3_WB_ES) != 0U))
    {
        g_stats.tx_errors++;
    }

    tx_len = (len < ETH_MIN_FRAME_LEN) ? ETH_MIN_FRAME_LEN : len;
    memcpy(g_tx_buf[idx], frame, len);
    if (tx_len > len)
    {
        memset(&g_tx_buf[idx][len], 0, (size_t)(tx_len - len));
    }
    dcache_clean(g_tx_buf[idx], tx_len);

    d->des0 = (uint32_t)&g_tx_buf[idx][0];
    d->des1 = 0U;
    d->des2 = (uint32_t)tx_len & TDES2_B1L_MASK;
    __DSB();
    d->des3 = TDES3_OWN | TDES3_FD | TDES3_LD | ((uint32_t)tx_len & TDES3_FL_MASK);
    __DSB();
    dcache_clean(d, sizeof(*d));

    g_tx_used[idx] = true;
    g_tx_head = (idx + 1U) % ETH_MAC_TX_DESC_CNT;

    /* Advancing the tail pointer kicks the TX DMA */
    ETH->DMACTDTPR = (uint32_t)&g_tx_desc[g_tx_head];

    g_stats.tx_frames++;
    return OK;
}

uint16_t eth_drv_mac_receive(uint8_t *buf, uint16_t buf_len)
{
    if (!g_initialised || (buf == NULL))
    {
        return 0U;
    }

    for (uint32_t n = 0; n < ETH_MAC_RX_DESC_CNT; n++)
    {
        uint32_t idx = g_rx_idx;
        eth_dma_desc_t *d = &g_rx_desc[idx];
        uint32_t des3;
        uint16_t len = 0U;

        dcache_invalidate(d, sizeof(*d));
        des3 = d->des3;

        if ((des3 & RDES3_OWN) != 0U)
        {
            return 0U;  /* still owned by DMA - nothing pending */
        }

        if (((des3 & RDES3_WB_CTXT) == 0U) &&
            ((des3 & (RDES3_WB_FD | RDES3_WB_LD)) == (RDES3_WB_FD | RDES3_WB_LD)) &&
            ((des3 & RDES3_WB_ES) == 0U))
        {
            len = (uint16_t)(des3 & RDES3_WB_PL_MASK);
            if (len > buf_len)
            {
                len = 0U;   /* caller buffer too small - drop */
                g_stats.rx_errors++;
            }
            else
            {
                dcache_invalidate(g_rx_buf[idx], len);
                memcpy(buf, g_rx_buf[idx], len);
                g_stats.rx_frames++;
            }
        }
        else
        {
            g_stats.rx_errors++;
        }

        /* Give the descriptor back and move the tail past it */
        eth_rx_desc_arm(idx);
        g_rx_idx = (idx + 1U) % ETH_MAC_RX_DESC_CNT;
        ETH->DMACRDTPR = (uint32_t)&g_rx_desc[g_rx_idx];

        if (len > 0U)
        {
            return len;
        }
    }

    return 0U;
}

bool eth_drv_mac_is_initialised(void)
{
    return g_initialised;
}

void eth_drv_mac_get_address(uint8_t mac_addr[ETH_MAC_ADDR_LEN])
{
    memcpy(mac_addr, g_mac_addr, ETH_MAC_ADDR_LEN);
}

const eth_mac_stats_t *eth_drv_mac_get_stats(void)
{
    return &g_stats;
}

/*============================================================================*/
/* Interrupt                                                                  */
/*============================================================================*/

void ETH_IRQHandler(void)
{
    uint32_t status = ETH->DMACSR;
    bool rx = false;

    if ((status & ETH_DMACSR_RI) != 0U)
    {
        rx = true;
    }
    if ((status & ETH_DMACSR_RBU) != 0U)
    {
        g_stats.rx_buffer_unavail++;
        rx = true;  /* let the task drain and re-arm descriptors */
    }
    if ((status & ETH_DMACSR_FBE) != 0U)
    {
        g_stats.fatal_bus_errors++;
    }

    /* All DMACSR status bits are write-1-to-clear */
    ETH->DMACSR = status;

    if (rx && (g_rx_notify != NULL))
    {
        g_rx_notify();
    }
}
