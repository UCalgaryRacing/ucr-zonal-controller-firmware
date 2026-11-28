#ifndef CONFIG_ETH_CONFIG_H_
#define CONFIG_ETH_CONFIG_H_

/*
 * Rear controller Ethernet configuration.
 *
 * The two 100BASE-T1 PHYs on each end of a link must take opposite roles:
 * exactly one MASTER and one SLAVE, otherwise the link never trains.
 * Front = MASTER, Rear = SLAVE.
 */

#include "eth_svc_link_ids.h"

#define ETH_CONFIG_NODE_ID              ETH_NODE_ID_REAR_CONTROLLER

/* Switch port (datasheet numbering, 1-based) carrying the inter-controller T1 link */
#define ETH_CONFIG_T1_LINK_PORT         1

/* true = 100BASE-T1 MASTER, false = SLAVE */
#define ETH_CONFIG_T1_LINK_MASTER       false

#endif /* CONFIG_ETH_CONFIG_H_ */
