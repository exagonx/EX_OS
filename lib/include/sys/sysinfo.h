/* <sys/sysinfo.h> - the machine at a glance, as Linux's (D29: HotSpot asks
 * the RAM and the load). libc_jdk.c fills it from /proc/meminfo,
 * /proc/uptime and /proc/loadavg (kernel 0.388); sizes in mem_unit bytes
 * (1024: kB, so 4 GB and more fit in 32 bits). */
#ifndef EXOS_SYS_SYSINFO_H
#define EXOS_SYS_SYSINFO_H
#include "../libc.h"

#define SI_LOAD_SHIFT 16

struct sysinfo {
    long           uptime;          /* seconds since boot */
    unsigned long  loads[3];        /* 1, 5, 15 minutes, << SI_LOAD_SHIFT */
    unsigned long  totalram, freeram, sharedram, bufferram;
    unsigned long  totalswap, freeswap;
    unsigned short procs;           /* threads */
    unsigned short pad;
    unsigned long  totalhigh, freehigh;
    unsigned int   mem_unit;
    char           _f[20 - 2 * sizeof(long) - sizeof(int) > 0 ? 20 - 2 * sizeof(long) - sizeof(int) : 1];
};

#ifdef __cplusplus
extern "C" {
#endif
int  sysinfo(struct sysinfo *s);
int  get_nprocs(void);
int  get_nprocs_conf(void);
long get_phys_pages(void);
long get_avphys_pages(void);
#ifdef __cplusplus
}
#endif
#endif
