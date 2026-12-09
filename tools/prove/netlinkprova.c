/* tools/prove/netlinkprova.c - NETLINK_ROUTE in the libc (D20c), for
 * tools/prova_netlink.sh. Run in QEMU as root with three cards (rete0
 * 10.0.2.x, rete1, rete2 on their own networks): dumps of links,
 * addresses, routes and neighbours, a route lookup as GLib's can_reach
 * does it, MSG_PEEK|MSG_TRUNC, errors and acks, then the notices of an
 * address change made with ipcfg, waited for in poll() next to a pipe.
 * Every line starts with "NL "; the last is "NL FINE TUTTO" or
 * "NL FINE MALE n". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <net/if.h>
#include <ifaddrs.h>
#include <netinet/ether.h>
#include <sys/wait.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>

static int male = 0;
#define CONTROLLA(c, ...) do { if (c) printf("NL ok   " __VA_ARGS__); \
                               else { printf("NL MALE " __VA_ARGS__); male++; } } while (0)

static unsigned int g_seq = 100;

static int manda(int fd, int tipo, int flag, const void *corpo, int lc, const void *attr, int la)
{
    char buf[256];
    struct nlmsghdr *n = (struct nlmsghdr *)buf;
    struct sockaddr_nl k;

    memset(buf, 0, sizeof(buf));
    n->nlmsg_len = NLMSG_LENGTH(lc);
    n->nlmsg_type = (unsigned short)tipo;
    n->nlmsg_flags = (unsigned short)(NLM_F_REQUEST | flag);
    n->nlmsg_seq = ++g_seq;
    memcpy(NLMSG_DATA(n), corpo, lc);
    if (attr) {
        memcpy(buf + NLMSG_ALIGN(n->nlmsg_len), attr, la);
        n->nlmsg_len = NLMSG_ALIGN(n->nlmsg_len) + la;
    }
    memset(&k, 0, sizeof(k));
    k.nl_family = AF_NETLINK;
    return (int)sendto(fd, buf, n->nlmsg_len, 0, (struct sockaddr *)&k, sizeof(k));
}

static char *ip4(const unsigned char *a)
{
    static char s[4][20];
    static int  k;

    k = (k + 1) & 3;
    snprintf(s[k], sizeof(s[k]), "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    return s[k];
}

/* reads until DONE (or one answer, or an error): what it saw */
typedef struct {
    int links, addrs, routes, neighs, errore, finito, msg, default_oif;
    char nomi[256], indirizzi[256], rotte[512];
    unsigned char gw[4];
} Visto;

static void leggi(int fd, Visto *v, int uno)
{
    static char buf[16384];

    memset(v, 0, sizeof(*v));
    v->errore = 1;      /* none seen */
    while (!v->finito) {
        struct sockaddr_nl da;
        socklen_t dl = sizeof(da);
        int n = (int)recvfrom(fd, buf, sizeof(buf), 0, (struct sockaddr *)&da, &dl);
        struct nlmsghdr *h;

        if (n <= 0) { printf("NL MALE recv %d errno %d\n", n, errno); male++; return; }
        if (da.nl_pid != 0 || da.nl_family != AF_NETLINK) { printf("NL MALE mittente %u\n", da.nl_pid); male++; }
        for (h = (struct nlmsghdr *)buf; NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
            v->msg++;
            if (h->nlmsg_seq != g_seq) { printf("NL MALE seq %u invece di %u\n", h->nlmsg_seq, g_seq); male++; }
            if (h->nlmsg_type == NLMSG_DONE) { v->finito = 1; break; }
            if (h->nlmsg_type == NLMSG_ERROR) {
                v->errore = ((struct nlmsgerr *)NLMSG_DATA(h))->error;
                v->finito = 1; break;
            }
            if (h->nlmsg_type == RTM_NEWLINK) {
                struct ifinfomsg *i = NLMSG_DATA(h);
                struct rtattr *a = IFLA_RTA(i);
                int l = IFLA_PAYLOAD(h);

                v->links++;
                for (; RTA_OK(a, l); a = RTA_NEXT(a, l))
                    if (a->rta_type == IFLA_IFNAME) {
                        char t[48];
                        snprintf(t, sizeof(t), "%s/%d/%s ", (char *)RTA_DATA(a), i->ifi_index,
                                 (i->ifi_flags & IFF_UP) ? "up" : "down");
                        strncat(v->nomi, t, sizeof(v->nomi) - strlen(v->nomi) - 1);
                    }
            } else if (h->nlmsg_type == RTM_NEWADDR) {
                struct ifaddrmsg *i = NLMSG_DATA(h);
                struct rtattr *a = IFA_RTA(i);
                int l = IFA_PAYLOAD(h);

                v->addrs++;
                for (; RTA_OK(a, l); a = RTA_NEXT(a, l))
                    if (a->rta_type == IFA_LOCAL) {
                        char t[48];
                        snprintf(t, sizeof(t), "%s/%u@%u ", ip4(RTA_DATA(a)), i->ifa_prefixlen, i->ifa_index);
                        strncat(v->indirizzi, t, sizeof(v->indirizzi) - strlen(v->indirizzi) - 1);
                    }
            } else if (h->nlmsg_type == RTM_NEWROUTE) {
                struct rtmsg *r = NLMSG_DATA(h);
                struct rtattr *a = RTM_RTA(r);
                int l = RTM_PAYLOAD(h), oif = 0;
                unsigned char dst[4] = {0}, gw[4] = {0};
                char t[80];

                v->routes++;
                for (; RTA_OK(a, l); a = RTA_NEXT(a, l)) {
                    if (a->rta_type == RTA_OIF) oif = *(int *)RTA_DATA(a);
                    if (a->rta_type == RTA_DST) memcpy(dst, RTA_DATA(a), 4);
                    if (a->rta_type == RTA_GATEWAY) memcpy(gw, RTA_DATA(a), 4);
                }
                if (r->rtm_table == RT_TABLE_MAIN && r->rtm_dst_len == 0) {
                    v->default_oif = oif; memcpy(v->gw, gw, 4);
                }
                snprintf(t, sizeof(t), "%s/%u%s%s@%d:%u ", ip4(dst), r->rtm_dst_len,
                         gw[0] ? " via " : "", gw[0] ? ip4(gw) : "", oif, r->rtm_table);
                strncat(v->rotte, t, sizeof(v->rotte) - strlen(v->rotte) - 1);
            } else if (h->nlmsg_type == RTM_NEWNEIGH) {
                v->neighs++;
            }
            if (uno && !(h->nlmsg_flags & NLM_F_MULTI)) v->finito = 1;
        }
    }
}

int main(void)
{
    struct sockaddr_nl s;
    socklen_t sl = sizeof(s);
    int fd, mon, fds[2], i, n, v;
    Visto vi;
    struct ifinfomsg ii;
    struct rtgenmsg g;
    struct rtmsg rm;
    struct ndmsg nd;
    char attr[8];
    struct ifaddrs *ia, *e;
    char buf[8192];

    printf("NL inizio\n");
    fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    CONTROLLA(fd >= 0, "socket %d\n", fd);
    CONTROLLA(socket(AF_NETLINK, SOCK_RAW, 9) < 0 && errno == EPROTONOSUPPORT, "NETLINK_AUDIT rifiutato\n");
    memset(&s, 0, sizeof(s)); s.nl_family = AF_NETLINK;
    CONTROLLA(bind(fd, (struct sockaddr *)&s, sizeof(s)) == 0, "bind\n");
    CONTROLLA(getsockname(fd, (struct sockaddr *)&s, &sl) == 0 && s.nl_family == AF_NETLINK &&
              s.nl_pid == (unsigned)getpid(), "getsockname pid %u (getpid %d)\n", s.nl_pid, getpid());
    v = 0; sl = sizeof(v);
    CONTROLLA(getsockopt(fd, SOL_SOCKET, SO_TYPE, &v, &sl) == 0 && v == SOCK_RAW, "SO_TYPE %d\n", v);
    sl = sizeof(v);
    CONTROLLA(getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &v, &sl) == 0 && v == AF_NETLINK, "SO_DOMAIN %d\n", v);

    memset(&ii, 0, sizeof(ii));
    manda(fd, RTM_GETLINK, NLM_F_DUMP, &ii, sizeof(ii), NULL, 0);
    leggi(fd, &vi, 0);
    printf("NL      link: %s\n", vi.nomi);
    CONTROLLA(vi.links == 4 && strstr(vi.nomi, "lo/1/up") && strstr(vi.nomi, "eth0/2/up") &&
              strstr(vi.nomi, "eth2/4/up"), "4 link (lo, eth0..eth2)\n");

    g.rtgen_family = AF_INET;
    manda(fd, RTM_GETADDR, NLM_F_DUMP, &g, sizeof(g), NULL, 0);
    leggi(fd, &vi, 0);
    printf("NL      indirizzi: %s\n", vi.indirizzi);
    CONTROLLA(vi.addrs == 4 && strstr(vi.indirizzi, "127.0.0.1/8@1") && strstr(vi.indirizzi, "10.0.2.15/24@2"),
              "4 indirizzi\n");
    g.rtgen_family = AF_PACKET;         /* as Firefox asks: every family */
    manda(fd, RTM_GETADDR, NLM_F_DUMP, &g, sizeof(g), NULL, 0);
    leggi(fd, &vi, 0);
    CONTROLLA(vi.addrs == 4, "AF_PACKET come Firefox: %d indirizzi\n", vi.addrs);
    g.rtgen_family = AF_INET6;
    manda(fd, RTM_GETADDR, NLM_F_DUMP, &g, sizeof(g), NULL, 0);
    leggi(fd, &vi, 0);
    CONTROLLA(vi.addrs == 0 && vi.finito && vi.errore == 1, "IPv6: vuoto con DONE\n");

    memset(&rm, 0, sizeof(rm));
    manda(fd, RTM_GETROUTE, NLM_F_DUMP, &rm, sizeof(rm), NULL, 0);
    leggi(fd, &vi, 0);
    printf("NL      rotte: %s\n", vi.rotte);
    CONTROLLA(vi.default_oif == 2 && vi.gw[0] == 10 && vi.gw[2] == 2 && vi.gw[3] == 2,
              "predefinita via 10.0.2.2 su eth0 (oif %d)\n", vi.default_oif);
    CONTROLLA(strstr(vi.rotte, "10.0.3.0/24@") && strstr(vi.rotte, "10.0.4.0/24@") &&
              strstr(vi.rotte, "127.0.0.0/8@1:255"), "rotte delle reti e locali\n");

    /* GLib's can_reach: one route, MSG_PEEK|MSG_TRUNC first */
    {
        struct rtattr *a = (struct rtattr *)attr;
        struct iovec iv = { NULL, 0 };
        struct msghdr mh;
        unsigned char d[4] = { 10, 0, 3, 77 };

        memset(&rm, 0, sizeof(rm)); rm.rtm_family = AF_INET; rm.rtm_dst_len = 32;
        rm.rtm_flags = RTM_F_FIB_MATCH;
        a->rta_type = RTA_DST; a->rta_len = RTA_LENGTH(4); memcpy(RTA_DATA(a), d, 4);
        manda(fd, RTM_GETROUTE, 0, &rm, sizeof(rm), attr, 8);
        memset(&mh, 0, sizeof(mh)); mh.msg_iov = &iv; mh.msg_iovlen = 1;
        n = (int)recvmsg(fd, &mh, MSG_PEEK | MSG_TRUNC);
        CONTROLLA(n > 16 && (mh.msg_flags & MSG_TRUNC), "PEEK|TRUNC: %d byte\n", n);
        leggi(fd, &vi, 1);
        printf("NL      verso 10.0.3.77: %s\n", vi.rotte);
        CONTROLLA(vi.routes == 1 && strstr(vi.rotte, "10.0.3.0/24@"), "rotta FIB_MATCH per 10.0.3.77\n");
        d[0] = 8; d[1] = 8; d[2] = 8; d[3] = 8; memcpy(RTA_DATA(a), d, 4);
        rm.rtm_flags = 0;
        manda(fd, RTM_GETROUTE, 0, &rm, sizeof(rm), attr, 8);
        leggi(fd, &vi, 1);
        printf("NL      verso 8.8.8.8: %s\n", vi.rotte);
        CONTROLLA(vi.routes == 1 && strstr(vi.rotte, "8.8.8.8/32 via 10.0.2.2@2"), "8.8.8.8 via il gateway\n");
    }

    memset(&nd, 0, sizeof(nd)); nd.ndm_family = AF_INET;
    manda(fd, RTM_GETNEIGH, NLM_F_DUMP, &nd, sizeof(nd), NULL, 0);
    leggi(fd, &vi, 0);
    CONTROLLA(vi.finito, "vicini: %d (DONE)\n", vi.neighs);

    manda(fd, RTM_GETRULE, NLM_F_DUMP, &rm, sizeof(rm), NULL, 0);
    leggi(fd, &vi, 0);
    CONTROLLA(vi.errore == -EOPNOTSUPP, "RTM_GETRULE: errore %d\n", vi.errore);
    memset(&ii, 0, sizeof(ii)); ii.ifi_index = 3;
    manda(fd, RTM_GETLINK, NLM_F_ACK, &ii, sizeof(ii), NULL, 0);
    leggi(fd, &vi, 1);
    CONTROLLA(vi.links == 1 && strstr(vi.nomi, "eth1/3"), "GETLINK indice 3: %s\n", vi.nomi);
    leggi(fd, &vi, 1);
    CONTROLLA(vi.errore == 0, "e l'ack\n");

    {   /* a child of fork: its first socket's port is its own pid */
        int p[2], figlio;
        unsigned int visto = 0;

        pipe(p);
        figlio = fork();
        if (figlio == 0) {
            int f = socket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
            struct sockaddr_nl x;
            socklen_t xl = sizeof(x);

            memset(&x, 0, sizeof(x)); x.nl_family = AF_NETLINK;
            bind(f, (struct sockaddr *)&x, sizeof(x));
            getsockname(f, (struct sockaddr *)&x, &xl);
            write(p[1], &x.nl_pid, 4);
            _exit(0);
        }
        read(p[0], &visto, 4);
        CONTROLLA(figlio > 0 && visto == (unsigned)figlio, "figlio di fork: porta %u, pid %d\n", visto, figlio);
        close(p[0]); close(p[1]);
    }
    {
        struct ether_addr *ea = ether_aton("52:54:0:0:0:3");

        CONTROLLA(ea && ea->ether_addr_octet[0] == 0x52 && ea->ether_addr_octet[5] == 3 &&
                  !strcmp(ether_ntoa(ea), "52:54:0:0:0:3"), "ether_aton/ntoa\n");
    }
    if (getifaddrs(&ia) == 0) {
        n = 0;
        for (e = ia; e; e = e->ifa_next) if (e->ifa_addr && e->ifa_addr->sa_family == AF_INET) n++;
        freeifaddrs(ia);
        CONTROLLA(n == 4, "getifaddrs: %d indirizzi IPv4\n", n);
    }
    CONTROLLA(if_nametoindex("eth2") == 4, "if_nametoindex(eth2)\n");

    /* the notices: a monitor socket, poll next to a pipe, ipcfg changes rete1 */
    mon = socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK, NETLINK_ROUTE);
    memset(&s, 0, sizeof(s)); s.nl_family = AF_NETLINK;
    s.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE;
    CONTROLLA(bind(mon, (struct sockaddr *)&s, sizeof(s)) == 0, "bind con i gruppi\n");
    sl = sizeof(s);
    getsockname(mon, (struct sockaddr *)&s, &sl);
    CONTROLLA(s.nl_pid != (unsigned)getpid() && s.nl_pid != 0, "seconda porta %u\n", s.nl_pid);
    CONTROLLA(recv(mon, buf, sizeof(buf), 0) < 0 && errno == EAGAIN, "niente avvisi senza cambiamenti\n");
    pipe(fds);
    {
        struct pollfd p[2];
        int r;

        p[0].fd = fds[0]; p[0].events = POLLIN;
        p[1].fd = mon;    p[1].events = POLLIN;
        r = poll(p, 2, 1500);
        CONTROLLA(r == 0, "poll fermo per 1.5 s (%d)\n", r);
        system("/bin/ipcfg -s rete1 -a 10.0.4.99 -m 255.255.255.0 > /dev/null");
        r = poll(p, 2, 5000);
        CONTROLLA(r == 1 && (p[1].revents & POLLIN), "poll svegliato dal cambio (%d %x)\n", r, p[1].revents);
    }
    {
        int nuovo = 0, via = 0, rnuova = 0, rvia = 0, giri;

        for (giri = 0; giri < 20; giri++) {
            struct sockaddr_nl da;
            socklen_t dl = sizeof(da);
            struct nlmsghdr *h;

            n = (int)recvfrom(mon, buf, sizeof(buf), 0, (struct sockaddr *)&da, &dl);
            if (n <= 0) break;
            for (h = (struct nlmsghdr *)buf; NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
                if (h->nlmsg_type == RTM_NEWADDR || h->nlmsg_type == RTM_DELADDR) {
                    struct ifaddrmsg *i = NLMSG_DATA(h);
                    struct rtattr *a = IFA_RTA(i);
                    int l = IFA_PAYLOAD(h);

                    for (; RTA_OK(a, l); a = RTA_NEXT(a, l))
                        if (a->rta_type == IFA_LOCAL) {
                            printf("NL      avviso %s %s (gruppo %x)\n",
                                   h->nlmsg_type == RTM_NEWADDR ? "NEWADDR" : "DELADDR",
                                   ip4(RTA_DATA(a)), da.nl_groups);
                            if (h->nlmsg_type == RTM_NEWADDR && !strcmp(ip4(RTA_DATA(a)), "10.0.4.99")) nuovo = 1;
                            if (h->nlmsg_type == RTM_DELADDR && !strcmp(ip4(RTA_DATA(a)), "10.0.4.15")) via = 1;
                        }
                } else if (h->nlmsg_type == RTM_NEWROUTE || h->nlmsg_type == RTM_DELROUTE) {
                    struct rtmsg *r = NLMSG_DATA(h);
                    struct rtattr *a = RTM_RTA(r);
                    int l = RTM_PAYLOAD(h);

                    for (; RTA_OK(a, l); a = RTA_NEXT(a, l))
                        if (a->rta_type == RTA_DST && r->rtm_table == RT_TABLE_LOCAL) {
                            printf("NL      avviso %s locale %s\n",
                                   h->nlmsg_type == RTM_NEWROUTE ? "NEWROUTE" : "DELROUTE", ip4(RTA_DATA(a)));
                            if (h->nlmsg_type == RTM_NEWROUTE && !strcmp(ip4(RTA_DATA(a)), "10.0.4.99")) rnuova = 1;
                            if (h->nlmsg_type == RTM_DELROUTE && !strcmp(ip4(RTA_DATA(a)), "10.0.4.15")) rvia = 1;
                        }
                } else printf("NL      avviso tipo %u\n", h->nlmsg_type);
            }
        }
        CONTROLLA(nuovo && via, "NEWADDR 10.0.4.99 e DELADDR 10.0.4.15\n");
        CONTROLLA(rnuova && rvia, "le rotte locali seguono\n");
    }
    system("/bin/ipcfg -s rete1 -a 10.0.4.15 -m 255.255.255.0 > /dev/null");
    usleep(300 * 1000);
    CONTROLLA(recv(mon, buf, sizeof(buf), MSG_DONTWAIT) > 0, "e di nuovo, rimesso com'era\n");
    close(mon);
    close(fd);
    if (male) printf("NL FINE MALE %d\n", male); else printf("NL FINE TUTTO\n");
    return male ? 1 : 0;
}
