/* =============================================================================
 * lib/include/resolv.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <resolv.h> - the resolver interface (30 November 2026).
 *
 * res_query, res_search, res_querydomain, res_mkquery, res_send, their
 * res_n* forms, dn_expand, dn_comp, dn_skipname: all in the libc, as glibc
 * does since 2.34 (lib/libc.c, "THE RESOLVER INTERFACE"). /lib/libresolv.so
 * only names the libc, for code that opens it with dlopen (Thunderbird's
 * DNS worker, Qt's QHostInfo) or links -lresolv.
 *
 * The server is the one DHCP gave the stack, read at every question: there
 * is no /etc/resolv.conf and no search list. res_init fills _res for who
 * reads it; it has nothing to load.
 * ============================================================================= */
#ifndef EXOS_RESOLV_H
#define EXOS_RESOLV_H

#include <netinet/in.h>
#include <netdb.h>
#include <arpa/nameser.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAXNS      3
#define MAXDNSRCH  6

/* options (glibc's values) */
#define RES_INIT      0x00000001
#define RES_DEBUG     0x00000002
#define RES_USEVC     0x00000008
#define RES_IGNTC     0x00000020
#define RES_RECURSE   0x00000040
#define RES_DEFNAMES  0x00000080
#define RES_STAYOPEN  0x00000100
#define RES_DNSRCH    0x00000200
#define RES_DEFAULT   (RES_RECURSE | RES_DEFNAMES | RES_DNSRCH)

struct __res_state {
    int                retrans, retry;
    unsigned long      options;
    int                nscount;
    struct sockaddr_in nsaddr_list[MAXNS];
    unsigned short     id;
    char              *dnsrch[MAXDNSRCH + 1];
    char               defdname[256];
};
typedef struct __res_state *res_state;

extern struct __res_state _res;
struct __res_state *__res_state(void);

int  res_init(void);
int  res_ninit(res_state st);
void res_close(void);
void res_nclose(res_state st);
int  res_query(const char *dname, int klass, int type, unsigned char *answer, int anslen);
int  res_nquery(res_state st, const char *dname, int klass, int type, unsigned char *answer, int anslen);
int  res_search(const char *dname, int klass, int type, unsigned char *answer, int anslen);
int  res_nsearch(res_state st, const char *dname, int klass, int type, unsigned char *answer, int anslen);
int  res_querydomain(const char *name, const char *domain, int klass, int type,
                     unsigned char *answer, int anslen);
int  res_nquerydomain(res_state st, const char *name, const char *domain, int klass, int type,
                      unsigned char *answer, int anslen);
int  res_mkquery(int op, const char *dname, int klass, int type, const unsigned char *data,
                 int datalen, const unsigned char *newrr, unsigned char *buf, int buflen);
int  res_nmkquery(res_state st, int op, const char *dname, int klass, int type,
                  const unsigned char *data, int datalen, const unsigned char *newrr,
                  unsigned char *buf, int buflen);
int  res_send(const unsigned char *msg, int msglen, unsigned char *answer, int anslen);
int  res_nsend(res_state st, const unsigned char *msg, int msglen, unsigned char *answer, int anslen);
int  dn_expand(const unsigned char *msg, const unsigned char *eom, const unsigned char *src,
               char *dst, int dstsiz);
int  dn_comp(const char *src, unsigned char *dst, int dstsiz, unsigned char **dnptrs,
             unsigned char **lastdnptr);
int  dn_skipname(const unsigned char *ptr, const unsigned char *eom);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_RESOLV_H */
