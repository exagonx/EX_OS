/* <netinet/ether.h> - Ethernet addresses (D20c, 9 December 2026: Firefox's
 * netlink service includes it). ether_ntoa writes "0:1:2:a:b:c" as glibc;
 * ether_aton reads it back (one or two hex digits per byte). Not here:
 * ether_ntohost, ether_hostton, ether_line (there is no /etc/ethers). */
#ifndef _NETINET_ETHER_H
#define _NETINET_ETHER_H
#include <netinet/if_ether.h>      /* glibc does the same: ARPHRD_*, ETH_* */

#ifdef __cplusplus
extern "C" {
#endif
char              *ether_ntoa(const struct ether_addr *a);
char              *ether_ntoa_r(const struct ether_addr *a, char *buf);
struct ether_addr *ether_aton(const char *s);
struct ether_addr *ether_aton_r(const char *s, struct ether_addr *a);
#ifdef __cplusplus
}
#endif
#endif
