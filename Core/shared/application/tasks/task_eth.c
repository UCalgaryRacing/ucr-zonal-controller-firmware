#include "task_eth.h"

#include "cmsis_os2.h"
#include "eth_svc_link.h"

#define TASK_ETH_RX_FLAG            (1UL << 0)
#define TASK_ETH_PERIOD_MS          10U     /* max wait between periodic runs */
#define TASK_ETH_RETRY_PERIOD_MS    1000U   /* hardware init retry interval */

static uint32_t g_next_periodic_ms;
static uint32_t g_next_retry_ms;

static void task_eth_try_init(uint32_t now)
{
    if (eth_svc_link_init(osThreadGetId(), TASK_ETH_RX_FLAG) != ETH_LINK_INIT_OK)
    {
        /* Drop power so the next attempt starts from a clean reset */
        eth_svc_link_deinit();
        g_next_retry_ms = now + TASK_ETH_RETRY_PERIOD_MS;
    }
}

void task_eth_init(void)
{
    uint32_t now = osKernelGetTickCount();

    g_next_periodic_ms = now;
    task_eth_try_init(now);
}

void task_eth_loop(void)
{
    uint32_t now = osKernelGetTickCount();

    if (!eth_svc_link_is_ready())
    {
        if ((int32_t)(now - g_next_retry_ms) >= 0)
        {
            task_eth_try_init(now);
        }
        osDelay(TASK_ETH_PERIOD_MS);
        return;
    }

    /* Sleep until a frame arrives (ISR sets the flag) or the next periodic slot */
    {
        int32_t wait = (int32_t)(g_next_periodic_ms - now);
        if (wait > 0)
        {
            (void)osThreadFlagsWait(TASK_ETH_RX_FLAG, osFlagsWaitAny, (uint32_t)wait);
        }
    }

    eth_svc_link_process();

    now = osKernelGetTickCount();
    if ((int32_t)(now - g_next_periodic_ms) >= 0)
    {
        g_next_periodic_ms = now + TASK_ETH_PERIOD_MS;
        eth_svc_link_periodic(now);
    }
}
