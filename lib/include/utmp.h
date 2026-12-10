/* <utmp.h> - the old names of <utmpx.h> (D47): the same list, the same
 * layout (glibc's struct utmp and struct utmpx are one). */
#ifndef EXOS_UTMP_H
#define EXOS_UTMP_H
#include "utmpx.h"

#define UTMP_FILE     _PATH_UTMP
#define WTMP_FILE     _PATH_WTMP
#define ut_name       ut_user
#define ut_time       ut_tv.tv_sec
#define ut_xtime      ut_tv.tv_sec
#define ut_addr       ut_addr_v6[0]

struct utmp {
    short              ut_type;
    int                ut_pid;
    char               ut_line[UT_LINESIZE];
    char               ut_id[4];
    char               ut_user[UT_NAMESIZE];
    char               ut_host[UT_HOSTSIZE];
    struct exit_status ut_exit;
    int                ut_session;
    struct { int tv_sec; int tv_usec; } ut_tv;
    int                ut_addr_v6[4];
    char               __glibc_reserved[20];
};

void         setutent(void);
void         endutent(void);
struct utmp *getutent(void);
struct utmp *getutid(const struct utmp *ut);
struct utmp *getutline(const struct utmp *ut);
struct utmp *pututline(const struct utmp *ut);
int          utmpname(const char *file);
void         updwtmp(const char *file, const struct utmp *ut);
#endif
