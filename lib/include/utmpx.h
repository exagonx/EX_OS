/* <utmpx.h> - who is logged in, as Linux's (D47: HotSpot's crash report asks
 * the boot time; who, w, uptime and servers count the users).
 * ! NO FILE BEHIND IT (the user's answer 2): EX-OS keeps no /var/run/utmp.
 * libc_jdk.c builds the list from the live system each time setutxent (or
 * the first getutxent) is called - a BOOT_TIME entry (now less the uptime)
 * and a USER_PROCESS for every session alive: the shell login started (on a
 * console, or for telnetd and sshd on a pty), the desktop accesso started.
 * So it can never be wrong; pututxline answers EPERM, there is no history
 * (wtmp, `last`). The layout is glibc's: code that copies fields compiles. */
#ifndef EXOS_UTMPX_H
#define EXOS_UTMPX_H
#include "libc.h"

#define UT_LINESIZE   32
#define UT_NAMESIZE   32
#define UT_HOSTSIZE   256

#define EMPTY          0
#define RUN_LVL        1
#define BOOT_TIME      2
#define NEW_TIME       3
#define OLD_TIME       4
#define INIT_PROCESS   5
#define LOGIN_PROCESS  6
#define USER_PROCESS   7
#define DEAD_PROCESS   8
#define ACCOUNTING     9

#define _PATH_UTMP     "/var/run/utmp"
#define _PATH_WTMP     "/var/log/wtmp"
#define UTMPX_FILE     _PATH_UTMP
#define WTMPX_FILE     _PATH_WTMP

struct exit_status { short e_termination; short e_exit; };

struct utmpx {
    short              ut_type;
    int                ut_pid;
    char               ut_line[UT_LINESIZE];   /* "tty1", "pts/3", ":0" */
    char               ut_id[4];
    char               ut_user[UT_NAMESIZE];
    char               ut_host[UT_HOSTSIZE];
    struct exit_status ut_exit;
    int                ut_session;
    struct { int tv_sec; int tv_usec; } ut_tv;  /* 32 bits, as glibc's file */
    int                ut_addr_v6[4];
    char               __glibc_reserved[20];
};

void          setutxent(void);
void          endutxent(void);
struct utmpx *getutxent(void);
struct utmpx *getutxid(const struct utmpx *ut);
struct utmpx *getutxline(const struct utmpx *ut);
struct utmpx *pututxline(const struct utmpx *ut);      /* EPERM: nothing to write */
int           utmpxname(const char *file);              /* only _PATH_UTMP */
void          updwtmpx(const char *file, const struct utmpx *ut);   /* no history: nothing */
#endif
