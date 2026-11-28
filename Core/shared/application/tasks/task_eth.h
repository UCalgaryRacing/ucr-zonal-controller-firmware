#ifndef TASKS_TASK_ETH_H_
#define TASKS_TASK_ETH_H_

/*
 * Ethernet task: owns the LAN9372 switch (SPI2) and the ETH MAC.
 * Brings the inter-controller T1 link up, retries on failure, dispatches
 * received messages and sends heartbeats.
 */

void task_eth_init(void);
void task_eth_loop(void);

#endif /* TASKS_TASK_ETH_H_ */
