/* <linux/seccomp.h> - syscall filters (D42, kernel/syscall/seccomp.c).
 * Linux's numbers and layouts; struct seccomp_data shows Linux's number of
 * the call (the kernel translates EX-OS's). No user notification fd:
 * SECCOMP_FILTER_FLAG_NEW_LISTENER answers EINVAL. */
#ifndef _UAPI_LINUX_SECCOMP_H
#define _UAPI_LINUX_SECCOMP_H
#include <linux/types.h>

#define SECCOMP_MODE_DISABLED   0
#define SECCOMP_MODE_STRICT     1
#define SECCOMP_MODE_FILTER     2

#define SECCOMP_SET_MODE_STRICT     0
#define SECCOMP_SET_MODE_FILTER     1
#define SECCOMP_GET_ACTION_AVAIL    2
#define SECCOMP_GET_NOTIF_SIZES     3

#define SECCOMP_FILTER_FLAG_TSYNC               (1UL << 0)
#define SECCOMP_FILTER_FLAG_LOG                 (1UL << 1)
#define SECCOMP_FILTER_FLAG_SPEC_ALLOW          (1UL << 2)
#define SECCOMP_FILTER_FLAG_NEW_LISTENER        (1UL << 3)
#define SECCOMP_FILTER_FLAG_TSYNC_ESRCH         (1UL << 4)
#define SECCOMP_FILTER_FLAG_WAIT_KILLABLE_RECV  (1UL << 5)

#define SECCOMP_RET_KILL_PROCESS 0x80000000U
#define SECCOMP_RET_KILL_THREAD  0x00000000U
#define SECCOMP_RET_KILL         SECCOMP_RET_KILL_THREAD
#define SECCOMP_RET_TRAP         0x00030000U
#define SECCOMP_RET_ERRNO        0x00050000U
#define SECCOMP_RET_USER_NOTIF   0x7fc00000U
#define SECCOMP_RET_TRACE        0x7ff00000U
#define SECCOMP_RET_LOG          0x7ffc0000U
#define SECCOMP_RET_ALLOW        0x7fff0000U

#define SECCOMP_RET_ACTION_FULL  0xffff0000U
#define SECCOMP_RET_ACTION       0x7fff0000U
#define SECCOMP_RET_DATA         0x0000ffffU

struct seccomp_data {
    int   nr;
    __u32 arch;
    __u64 instruction_pointer;
    __u64 args[6];
};

struct seccomp_notif_sizes {
    __u16 seccomp_notif;
    __u16 seccomp_notif_resp;
    __u16 seccomp_data;
};
#endif
