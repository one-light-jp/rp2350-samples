// lwIP (通信の手順を受け持つライブラリー) の設定
#pragma once
#define NO_SYS                      1       // OS なし
#define SYS_LIGHTWEIGHT_PROT        0
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (40 * 1024)
#define MEMP_NUM_TCP_PCB            12
#define MEMP_NUM_TCP_SEG            40
#define PBUF_POOL_SIZE              4       // 受けたフレームは PBUF_RAM に置く
#define TCP_MSS                     1460
#define TCP_WND                     (4 * TCP_MSS)
#define TCP_SND_BUF                 (12 * TCP_MSS)
#define TCP_SND_QUEUELEN            36
#define TCP_MSL                     1000    // 閉じた後の待ち時間を短くする
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1
#define LWIP_DHCP                   1
#define LWIP_AUTOIP                 1       // DHCP がいなければ 169.254.x.x にする
#define LWIP_DHCP_AUTOIP_COOP       1
#define LWIP_DHCP_AUTOIP_COOP_TRIES 3
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_STATS                  0
