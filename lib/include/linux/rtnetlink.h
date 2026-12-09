/* <linux/rtnetlink.h> - links, addresses, routes and neighbours over
 * NETLINK_ROUTE (D20c, 9 December 2026). Linux's layout and numbers; what
 * EX-OS answers (and what not) is said at NETLINK in lib/libc.c. */
#ifndef _LINUX_RTNETLINK_H
#define _LINUX_RTNETLINK_H
#include <linux/types.h>
#include <linux/netlink.h>
#include <linux/if_link.h>
#include <linux/if_addr.h>
#include <linux/neighbour.h>

#define RTNL_FAMILY_IPMR        128
#define RTNL_FAMILY_IP6MR       129
#define RTNL_FAMILY_MAX         129

enum {
    RTM_BASE        = 16,
    RTM_NEWLINK     = 16, RTM_DELLINK, RTM_GETLINK, RTM_SETLINK,
    RTM_NEWADDR     = 20, RTM_DELADDR, RTM_GETADDR,
    RTM_NEWROUTE    = 24, RTM_DELROUTE, RTM_GETROUTE,
    RTM_NEWNEIGH    = 28, RTM_DELNEIGH, RTM_GETNEIGH,
    RTM_NEWRULE     = 32, RTM_DELRULE, RTM_GETRULE,
    RTM_NEWQDISC    = 36, RTM_DELQDISC, RTM_GETQDISC,
    RTM_NEWTCLASS   = 40, RTM_DELTCLASS, RTM_GETTCLASS,
    RTM_NEWTFILTER  = 44, RTM_DELTFILTER, RTM_GETTFILTER,
    RTM_NEWACTION   = 48, RTM_DELACTION, RTM_GETACTION,
    RTM_NEWPREFIX   = 52,
    RTM_GETMULTICAST = 58,
    RTM_GETANYCAST  = 62,
    RTM_NEWNEIGHTBL = 64, RTM_GETNEIGHTBL = 66, RTM_SETNEIGHTBL,
    RTM_NEWNDUSEROPT = 68,
    RTM_NEWADDRLABEL = 72, RTM_DELADDRLABEL, RTM_GETADDRLABEL,
    RTM_GETDCB      = 78, RTM_SETDCB,
    RTM_NEWNETCONF  = 80, RTM_DELNETCONF, RTM_GETNETCONF = 82,
    RTM_NEWMDB      = 84, RTM_DELMDB, RTM_GETMDB,
    RTM_NEWNSID     = 88, RTM_DELNSID, RTM_GETNSID,
    RTM_NEWSTATS    = 92, RTM_GETSTATS = 94,
    RTM_NEWNEXTHOP  = 104, RTM_DELNEXTHOP, RTM_GETNEXTHOP,
    __RTM_MAX
};
#define RTM_MAX         (((__RTM_MAX + 3) & ~3) - 1)
#define RTM_NR_MSGTYPES (RTM_MAX + 1 - RTM_BASE)
#define RTM_NR_FAMILIES (RTM_NR_MSGTYPES >> 2)
#define RTM_FAM(cmd)    (((cmd) - RTM_BASE) >> 2)

struct rtattr {
    unsigned short rta_len;
    unsigned short rta_type;
};
#define RTA_ALIGNTO         4U
#define RTA_ALIGN(len)      (((len) + RTA_ALIGNTO - 1) & ~(RTA_ALIGNTO - 1))
#define RTA_OK(rta, len)    ((len) >= (int)sizeof(struct rtattr) && \
                             (rta)->rta_len >= sizeof(struct rtattr) && \
                             (rta)->rta_len <= (len))
#define RTA_NEXT(rta, attrlen) ((attrlen) -= RTA_ALIGN((rta)->rta_len), \
                             (struct rtattr *)(((char *)(rta)) + RTA_ALIGN((rta)->rta_len)))
#define RTA_LENGTH(len)     (RTA_ALIGN(sizeof(struct rtattr)) + (len))
#define RTA_SPACE(len)      RTA_ALIGN(RTA_LENGTH(len))
#define RTA_DATA(rta)       ((void *)(((char *)(rta)) + RTA_LENGTH(0)))
#define RTA_PAYLOAD(rta)    ((int)((rta)->rta_len) - RTA_LENGTH(0))

struct rtmsg {
    unsigned char rtm_family;
    unsigned char rtm_dst_len;
    unsigned char rtm_src_len;
    unsigned char rtm_tos;
    unsigned char rtm_table;
    unsigned char rtm_protocol;
    unsigned char rtm_scope;
    unsigned char rtm_type;
    unsigned      rtm_flags;
};

enum {
    RTN_UNSPEC, RTN_UNICAST, RTN_LOCAL, RTN_BROADCAST, RTN_ANYCAST,
    RTN_MULTICAST, RTN_BLACKHOLE, RTN_UNREACHABLE, RTN_PROHIBIT, RTN_THROW,
    RTN_NAT, RTN_XRESOLVE,
    __RTN_MAX
};
#define RTN_MAX (__RTN_MAX - 1)

#define RTPROT_UNSPEC   0
#define RTPROT_REDIRECT 1
#define RTPROT_KERNEL   2
#define RTPROT_BOOT     3
#define RTPROT_STATIC   4
#define RTPROT_RA       9
#define RTPROT_MRT      10
#define RTPROT_ZEBRA    11
#define RTPROT_DHCP     16

enum rt_scope_t {
    RT_SCOPE_UNIVERSE = 0,
    RT_SCOPE_SITE = 200,
    RT_SCOPE_LINK = 253,
    RT_SCOPE_HOST = 254,
    RT_SCOPE_NOWHERE = 255
};

#define RTM_F_NOTIFY        0x100
#define RTM_F_CLONED        0x200
#define RTM_F_EQUALIZE      0x400
#define RTM_F_PREFIX        0x800
#define RTM_F_LOOKUP_TABLE  0x1000
#define RTM_F_FIB_MATCH     0x2000
#define RTM_F_OFFLOAD       0x4000
#define RTM_F_TRAP          0x8000

enum rt_class_t {
    RT_TABLE_UNSPEC = 0,
    RT_TABLE_COMPAT = 252,
    RT_TABLE_DEFAULT = 253,
    RT_TABLE_MAIN = 254,
    RT_TABLE_LOCAL = 255,
    RT_TABLE_MAX = 0xFFFFFFFF
};

enum rtattr_type_t {
    RTA_UNSPEC, RTA_DST, RTA_SRC, RTA_IIF, RTA_OIF, RTA_GATEWAY, RTA_PRIORITY,
    RTA_PREFSRC, RTA_METRICS, RTA_MULTIPATH, RTA_PROTOINFO, RTA_FLOW,
    RTA_CACHEINFO, RTA_SESSION, RTA_MP_ALGO, RTA_TABLE, RTA_MARK, RTA_MFC_STATS,
    RTA_VIA, RTA_NEWDST, RTA_PREF, RTA_ENCAP_TYPE, RTA_ENCAP, RTA_EXPIRES,
    RTA_PAD, RTA_UID, RTA_TTL_PROPAGATE, RTA_IP_PROTO, RTA_SPORT, RTA_DPORT,
    RTA_NH_ID,
    __RTA_MAX
};
#define RTA_MAX (__RTA_MAX - 1)

#define RTM_RTA(r)      ((struct rtattr *)(((char *)(r)) + NLMSG_ALIGN(sizeof(struct rtmsg))))
#define RTM_PAYLOAD(n)  NLMSG_PAYLOAD(n, sizeof(struct rtmsg))

struct rtnexthop {
    unsigned short rtnh_len;
    unsigned char  rtnh_flags;
    unsigned char  rtnh_hops;
    int            rtnh_ifindex;
};
#define RTNH_ALIGNTO        4
#define RTNH_ALIGN(len)     (((len) + RTNH_ALIGNTO - 1) & ~(RTNH_ALIGNTO - 1))
#define RTNH_OK(rtnh, len)  ((rtnh)->rtnh_len >= sizeof(struct rtnexthop) && \
                             ((int)(rtnh)->rtnh_len) <= (len))
#define RTNH_NEXT(rtnh)     ((struct rtnexthop *)(((char *)(rtnh)) + RTNH_ALIGN((rtnh)->rtnh_len)))
#define RTNH_LENGTH(len)    (RTNH_ALIGN(sizeof(struct rtnexthop)) + (len))
#define RTNH_SPACE(len)     RTNH_ALIGN(RTNH_LENGTH(len))
#define RTNH_DATA(rtnh)     ((struct rtattr *)(((char *)(rtnh)) + RTNH_LENGTH(0)))

struct rtgenmsg {
    unsigned char rtgen_family;
};

struct ifinfomsg {
    unsigned char  ifi_family;
    unsigned char  __ifi_pad;
    unsigned short ifi_type;
    int            ifi_index;
    unsigned       ifi_flags;
    unsigned       ifi_change;
};

/* the groups as a mask, for bind's nl_groups */
#define RTMGRP_LINK             1
#define RTMGRP_NOTIFY           2
#define RTMGRP_NEIGH            4
#define RTMGRP_TC               8
#define RTMGRP_IPV4_IFADDR      0x10
#define RTMGRP_IPV4_MROUTE      0x20
#define RTMGRP_IPV4_ROUTE       0x40
#define RTMGRP_IPV4_RULE        0x80
#define RTMGRP_IPV6_IFADDR      0x100
#define RTMGRP_IPV6_MROUTE      0x200
#define RTMGRP_IPV6_ROUTE       0x400
#define RTMGRP_IPV6_IFINFO      0x800
#define RTMGRP_DECnet_IFADDR    0x1000
#define RTMGRP_DECnet_ROUTE     0x4000
#define RTMGRP_IPV6_PREFIX      0x20000

/* the groups by number, for NETLINK_ADD_MEMBERSHIP */
enum rtnetlink_groups {
    RTNLGRP_NONE, RTNLGRP_LINK, RTNLGRP_NOTIFY, RTNLGRP_NEIGH, RTNLGRP_TC,
    RTNLGRP_IPV4_IFADDR, RTNLGRP_IPV4_MROUTE, RTNLGRP_IPV4_ROUTE,
    RTNLGRP_IPV4_RULE, RTNLGRP_IPV6_IFADDR, RTNLGRP_IPV6_MROUTE,
    RTNLGRP_IPV6_ROUTE, RTNLGRP_IPV6_IFINFO, RTNLGRP_DECnet_IFADDR,
    RTNLGRP_NOP2, RTNLGRP_DECnet_ROUTE, RTNLGRP_DECnet_RULE, RTNLGRP_NOP4,
    RTNLGRP_IPV6_PREFIX, RTNLGRP_IPV6_RULE, RTNLGRP_ND_USEROPT,
    RTNLGRP_PHONET_IFADDR, RTNLGRP_PHONET_ROUTE, RTNLGRP_DCB,
    RTNLGRP_IPV4_NETCONF, RTNLGRP_IPV6_NETCONF, RTNLGRP_MDB, RTNLGRP_MPLS_ROUTE,
    RTNLGRP_NSID, RTNLGRP_MPLS_NETCONF, RTNLGRP_IPV4_MROUTE_R,
    RTNLGRP_IPV6_MROUTE_R, RTNLGRP_NEXTHOP, RTNLGRP_BRVLAN,
    __RTNLGRP_MAX
};
#define RTNLGRP_MAX (__RTNLGRP_MAX - 1)

#define RTEXT_FILTER_VF         (1 << 0)
#define RTEXT_FILTER_BRVLAN     (1 << 1)
#define RTEXT_FILTER_SKIP_STATS (1 << 3)
#endif
