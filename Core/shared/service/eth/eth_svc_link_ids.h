#ifndef SERVICE_ETH_SVC_LINK_IDS_H_
#define SERVICE_ETH_SVC_LINK_IDS_H_

/*
 * Node and message identifiers for the inter-controller Ethernet link.
 * Shared by every controller so both ends agree on the numbering.
 */

/*============================================================================*/
/* Nodes                                                                      */
/*============================================================================*/

#define ETH_NODE_ID_BROADCAST           0x00U
#define ETH_NODE_ID_FRONT_CONTROLLER    0x01U
#define ETH_NODE_ID_REAR_CONTROLLER     0x02U
#define ETH_NODE_ID_MAX                 0x07U   /* highest node ID tracked */

/*============================================================================*/
/* Messages                                                                   */
/*============================================================================*/

/* 0x00 - 0x0F reserved for the link service itself */
#define ETH_MSG_ID_HEARTBEAT            0x00U

/* Application messages start here */
#define ETH_MSG_ID_USER_BASE            0x10U
#define ETH_MSG_ID_ECHO_REQUEST         0x10U   /* payload echoed back as ECHO_REPLY */
#define ETH_MSG_ID_ECHO_REPLY           0x11U

#endif /* SERVICE_ETH_SVC_LINK_IDS_H_ */
