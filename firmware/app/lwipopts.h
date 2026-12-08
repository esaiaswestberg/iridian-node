// Settings for the lwIP network library. It runs on core 0 only, with no
// operating system.
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

#define NO_SYS                   1
#define LWIP_SOCKET              0
#define LWIP_NETCONN             0
#define SYS_LIGHTWEIGHT_PROT     0

#define LWIP_IPV4                1
#define LWIP_IPV6                0
#define LWIP_UDP                 1
#define LWIP_TCP                 0   // until the web page is written
#define LWIP_DHCP                1
#define LWIP_IGMP                1   // for sACN multicast
#define LWIP_ACD                 0
#define LWIP_DHCP_DOES_ACD_CHECK 0
#define IP_REASSEMBLY            0   // Art-Net and sACN fit in one packet
#define IP_FRAG                  0
// All five answers to a desk must wait while its hardware address is looked up.
// Without this, lwIP keeps only the last.
#define ARP_QUEUEING             1
#define ARP_QUEUE_LEN            6
#define MEMP_NUM_ARP_QUEUE       24

#ifndef MEM_ALIGNMENT                // the tests run on a 64-bit computer
#define MEM_ALIGNMENT            4
#endif
#define MEM_SIZE                 8000
#define MEMP_NUM_IGMP_GROUP      8
#define PBUF_POOL_SIZE           16
#define PBUF_POOL_BUFSIZE        1536   // a whole frame in one piece
#define LWIP_NETIF_TX_SINGLE_PBUF 1

#define LWIP_NETIF_HOSTNAME      1
#define LWIP_STATS               0

#endif
