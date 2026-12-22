/* =============================================================================
 * lib/libc_linux.c
 * EX-OS — Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * syscall() with Linux's numbers (D45, the user's answer 1, 9 December 2026)
 *
 * Chromium's sandbox (Exilla), OpenJDK (SYS_futex, SYS_memfd_create,
 * SYS_membarrier), Rust's std (futex, getrandom, statx) and GLib call the
 * kernel by number. EX-OS enters by int 0x80 with numbers of its own, so the
 * libc answers Linux's numbers of the architecture (lib/include/
 * exos_linux_nr.h, written by tools/linux-syscall-nr.py from the kernel's
 * headers) with the functions it already has: glibc's convention, -1 and
 * errno. Included by lib/libc.c wherever EXOS_LIBC_PORTATI is (openat & c.
 * live there): the static libc for ported software AND ld-exos.so, the
 * shared libc of every dynamic program (tools/costruisci-ld.sh; checked
 * 15/12/2026, voce 180 F: its syscall() jumps on numbers up to 439 at 32 and
 * 64 bit). Only the floppy's libc.so (EXOS_LIBC_SO) and the system's own
 * libc.a keep the gettid-only syscall() (libc.c).
 *
 * ! THE STRUCTURES ARE EX-OS'S (struct stat, timespec with a 64-bit time_t at
 * 32 bit too...): what a program compiled against EX-OS's headers passes.
 * ! A NUMBER NOT LISTED IS ENOSYS, as a Linux built without that feature:
 * the header defines only what is answered here.
 *
 * FUTEX on SYS_ATTESA_DORMI/SVEGLIA (the words of a process) and the
 * _COMUNE pair (shared memory, keyed by the frame): WAIT, WAKE, the BITSET
 * forms (the bitset is not filtered: a waiter woken for another bit sees
 * a spurious wake-up, which futex(2) tells every caller to expect),
 * REQUEUE and CMP_REQUEUE (everybody woken instead of moved: the same),
 * WAKE_OP done atomically here. The kernel's sleep returns 0 for a wake, a
 * timeout or a signal alike: ETIMEDOUT is read from the clock. The PI
 * operations are ENOSYS, as a Linux without CONFIG_FUTEX_PI.
 * ============================================================================= */
#include "include/exos_linux_nr.h"

static long long lx_ora_ns(int orologio)
{
    struct timespec t = { 0, 0 };

    clock_gettime(orologio, &t);
    return (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
}

static int32_t lx_dormi(volatile int *dove, int atteso, uint32_t ms, int condiviso)
{
    if (condiviso) {
        int32_t r = punto_eintr(_syscall3(pn(SYS_ATTESA_DORMI_COMUNE), (uintptr_t)dove, (uint32_t)atteso, ms));

        if (r != -EINVAL) return r;
    }
    return punto_eintr(_syscall3(pn(SYS_ATTESA_DORMI), (uintptr_t)dove, (uint32_t)atteso, ms));
}

static int32_t lx_sveglia(volatile int *dove, int quanti, int condiviso)
{
    if (quanti <= 0) return 0;          /* the kernel's 0 means "all" */
    if (condiviso) {
        int32_t r = _syscall2(SYS_ATTESA_SVEGLIA_COMUNE, (uintptr_t)dove, (uint32_t)quanti);

        if (r != -EINVAL) return r;
    }
    return _syscall2(SYS_ATTESA_SVEGLIA, (uintptr_t)dove, (uint32_t)quanti);
}

/* WAIT: fine < 0 = forever, else the MONOTONIC deadline in ns */
static long lx_futex_attendi(volatile int *dove, int atteso, long long fine, int condiviso)
{
    for (;;) {
        uint32_t ms = 0;
        int      tagliato = 0;
        int32_t  r;

        if (fine >= 0) {
            long long resta = fine - lx_ora_ns(1);

            if (resta <= 0) {
                if (*dove != atteso) { errno = EAGAIN; return -1; }
                errno = ETIMEDOUT; return -1;
            }
            resta = (resta + 999999) / 1000000;
            if (resta > 0x40000000LL) { resta = 0x40000000LL; tagliato = 1; }
            ms = (uint32_t)resta;
        }
        r = lx_dormi(dove, atteso, ms, condiviso);
        if (r == -EAGAIN) { errno = EAGAIN; return -1; }
        if (r < 0) { errno = -r; return -1; }
        if (fine < 0) return 0;
        if (lx_ora_ns(1) >= fine) { errno = ETIMEDOUT; return -1; }
        if (!(tagliato && *dove == atteso)) return 0;
    }
}

static int lx_cmpxchg(volatile int *dove, int atteso, int nuovo)
{
    return mutex_cmpxchg(dove, atteso, nuovo);
}

static long lx_futex(volatile int *dove, int op, int val, long t, volatile int *dove2, int val3)
{
    int       cmd = op & 127, condiviso = !(op & 128);
    long long fine = -1;

    switch (cmd) {
    case 0:     /* FUTEX_WAIT: a relative timeout */
    case 9:     /* FUTEX_WAIT_BITSET: an absolute one, MONOTONIC or REALTIME (256) */
        if (cmd == 9 && val3 == 0) { errno = EINVAL; return -1; }
        if (t) {
            const struct timespec *ts = (const struct timespec *)t;

            if (ts->tv_sec < 0 || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L) { errno = EINVAL; return -1; }
            fine = (long long)ts->tv_sec * 1000000000LL + ts->tv_nsec;
            if (cmd == 0)          fine += lx_ora_ns(1);
            else if (op & 256)     fine += lx_ora_ns(1) - lx_ora_ns(0);   /* REALTIME to MONOTONIC, once */
            if (fine < 0) fine = 0;
        }
        return lx_futex_attendi(dove, val, fine, condiviso);
    case 1:     /* FUTEX_WAKE */
    case 10:    /* FUTEX_WAKE_BITSET */
        if (cmd == 10 && val3 == 0) { errno = EINVAL; return -1; }
        return lx_sveglia(dove, val, condiviso);
    case 4:     /* FUTEX_CMP_REQUEUE */
        if (*dove != val3) { errno = EAGAIN; return -1; }
        /* fall through */
    case 3: {   /* FUTEX_REQUEUE: all woken, none moved */
        int32_t n = lx_sveglia(dove, 0x7FFFFFFF, condiviso);

        return n < 0 ? 0 : n;
    }
    case 5: {   /* FUTEX_WAKE_OP */
        int  o = (val3 >> 28) & 7, c = (val3 >> 24) & 15;
        int  oa = (val3 << 8) >> 20, ca = (val3 << 20) >> 20;   /* 12 bits, signed */
        int  vecchio, nuovo, vero, n;

        if ((val3 >> 28) & 8) oa = (oa < 0 || oa > 31) ? 0 : (1 << oa);   /* FUTEX_OP_OPARG_SHIFT */
        do {
            vecchio = *dove2;
            switch (o) {
            case 0: nuovo = oa; break;              /* SET */
            case 1: nuovo = vecchio + oa; break;    /* ADD */
            case 2: nuovo = vecchio | oa; break;    /* OR */
            case 3: nuovo = vecchio & ~oa; break;   /* ANDN */
            case 4: nuovo = vecchio ^ oa; break;    /* XOR */
            default: errno = ENOSYS; return -1;
            }
        } while (lx_cmpxchg(dove2, vecchio, nuovo) != vecchio);
        switch (c) {
        case 0: vero = vecchio == ca; break;
        case 1: vero = vecchio != ca; break;
        case 2: vero = vecchio <  ca; break;
        case 3: vero = vecchio <= ca; break;
        case 4: vero = vecchio >  ca; break;
        case 5: vero = vecchio >= ca; break;
        default: errno = ENOSYS; return -1;
        }
        n = lx_sveglia(dove, val, condiviso);
        if (n < 0) n = 0;
        if (vero) { int m = lx_sveglia(dove2, (int)t, condiviso); if (m > 0) n += m; }
        return n;
    }
    }
    errno = ENOSYS;          /* the PI operations, FUTEX_FD, FUTEX_WAITV... */
    return -1;
}

/* the 64-bit offset of i386's pread64 and pwrite64 comes in two words */
#if defined(__x86_64__)
#define LX_OFF(a, i)    ((off64_t)(a)[i])
#else
#define LX_OFF(a, i)    ((off64_t)(unsigned long)(a)[i] | ((off64_t)(a)[(i) + 1] << 32))
#endif

long syscall(long numero, ...)
{
    long    a[6];
    __builtin_va_list ap;
    int     i;

    __builtin_va_start(ap, numero);
    for (i = 0; i < 6; i++) a[i] = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);

#define P(i)    ((void *)a[i])
#define S(i)    ((const char *)a[i])
#define I(i)    ((int)a[i])
#define U(i)    ((unsigned int)a[i])
#define Z(i)    ((size_t)a[i])
    switch (numero) {
    case __NR_read:            return read(I(0), P(1), Z(2));
    case __NR_write:           return write(I(0), P(1), Z(2));
    case __NR_open:            return open(S(0), I(1), U(2));
    case __NR_openat:          return openat(I(0), S(1), I(2), U(3));
    case __NR_close:           return close(I(0));
    case __NR_poll:            return poll(P(0), (unsigned long)a[1], I(2));
    case __NR_lseek:           return lseek(I(0), (off_t)a[1], I(2));
    case __NR_mprotect:        return mprotect(P(0), Z(1), I(2));
    case __NR_munmap:          return munmap(P(0), Z(1));
    case __NR_ioctl:           return ioctl(I(0), (unsigned long)a[1], P(2));
    case __NR_readv:           return readv(I(0), P(1), I(2));
    case __NR_writev:          return writev(I(0), P(1), I(2));
    case __NR_pread64:         return pread64(I(0), P(1), Z(2), LX_OFF(a, 3));
    case __NR_pwrite64:        return pwrite64(I(0), P(1), Z(2), LX_OFF(a, 3));
    case __NR_access:          return access(S(0), I(1));
    case __NR_faccessat:       return faccessat(I(0), S(1), I(2), 0);
    case __NR_faccessat2:      return faccessat(I(0), S(1), I(2), I(3));
    case __NR_pipe:            return pipe(P(0));
    case __NR_pipe2:           return pipe2(P(0), I(1));
    case __NR_sched_yield:     return sched_yield();
    case __NR_msync:           return msync(P(0), Z(1), I(2));
    case __NR_madvise:         return madvise(P(0), Z(1), I(2));
    case __NR_mincore:         return mincore(P(0), Z(1), P(2));
    case __NR_dup:             return dup(I(0));
    case __NR_dup2:            return dup2(I(0), I(1));
    case __NR_dup3:            return dup3(I(0), I(1), I(2));
    case __NR_nanosleep:       return nanosleep(P(0), P(1));
    case __NR_clock_nanosleep: {    /* the function answers the error, the call -1 */
        int r = clock_nanosleep(I(0), I(1), P(2), P(3));

        if (r) { errno = r; return -1; }
        return 0;
    }
    case __NR_clock_gettime:   return clock_gettime(I(0), P(1));
    case __NR_clock_getres:    return clock_getres(I(0), P(1));
    case __NR_gettimeofday:    return gettimeofday(P(0), P(1));
    case __NR_getpid:          return getpid();
    case __NR_getppid:         return getppid();
    case __NR_gettid:          return filo_id();
#if defined(__x86_64__)
    case 224:                  return filo_id();   /* <sys/syscall.h> said 224 at 64 bit too until D45 */
#endif
    case __NR_fork:            return fork();
    case __NR_vfork:           return fork();
    case __NR_execve:          return execve(S(0), P(1), P(2));
    case __NR_exit_group:      _exit(I(0));
    case __NR_wait4:           return __exos_wait4_u(I(0), P(1), I(2), P(3));
    case __NR_waitid:          if (a[4]) memset(P(4), 0, sizeof(struct rusage));
                               return waitid(U(0), U(1), P(2), I(3));
    case __NR_kill:            return kill(I(0), I(1));
    case __NR_uname:           return uname(P(0));
    case __NR_flock:           return flock(I(0), I(1));
    case __NR_fsync:           return fsync(I(0));
    case __NR_fdatasync:       return fdatasync(I(0));
    case __NR_truncate:        return truncate(S(0), (off_t)a[1]);
    case __NR_ftruncate:       return ftruncate(I(0), (off_t)a[1]);
    case __NR_getcwd: {         /* the call answers the length, with the 0 */
        char *r = getcwd(P(0), Z(1));

        return r ? (long)strlen(r) + 1 : -1;
    }
    case __NR_chdir:           return chdir(S(0));
    case __NR_fchdir:          return fchdir(I(0));
    case __NR_rename:          return rename(S(0), S(1));
    case __NR_renameat:        return renameat(I(0), S(1), I(2), S(3));
    case __NR_mkdir:           return mkdir(S(0), U(1));
    case __NR_mkdirat:         return mkdirat(I(0), S(1), U(2));
    case __NR_rmdir:           return rmdir(S(0));
    case __NR_link:            return link(S(0), S(1));
    case __NR_linkat:          return linkat(I(0), S(1), I(2), S(3), I(4));
    case __NR_unlink:          return unlink(S(0));
    case __NR_unlinkat:        return unlinkat(I(0), S(1), I(2));
    case __NR_symlink:         return symlink(S(0), S(1));
    case __NR_symlinkat:       return symlinkat(S(0), I(1), S(2));
    case __NR_readlink:        return readlink(S(0), P(1), Z(2));
    case __NR_readlinkat:      return readlinkat(I(0), S(1), P(2), Z(3));
    case __NR_chmod:           return chmod(S(0), U(1));
    case __NR_fchmod:          return fchmod(I(0), U(1));
    case __NR_fchmodat:        return fchmodat(I(0), S(1), U(2), 0);
    case __NR_chown:           return chown(S(0), U(1), U(2));
    case __NR_fchown:          return fchown(I(0), U(1), U(2));
    case __NR_lchown:          return lchown(S(0), U(1), U(2));
    case __NR_fchownat:        return fchownat(I(0), S(1), U(2), U(3), I(4));
    case __NR_utimensat:       return utimensat(I(0), S(1), P(2), I(3));
    case __NR_umask:           return umask(U(0));
    case __NR_mknod:           return mknod(S(0), U(1), U(2));
    case __NR_mknodat:         return mknodat(I(0), S(1), U(2), U(3));
    case __NR_getrlimit:       return getrlimit(I(0), P(1));
    case __NR_setrlimit:       return setrlimit(I(0), P(1));
    case __NR_prlimit64: {      /* this process only; struct rlimit64 is two 64-bit words */
        unsigned long long *nuovo = P(2), *vecchio = P(3);
        struct rlimit       r;

        if (a[0] && I(0) != getpid()) { errno = EPERM; return -1; }
        if (vecchio) {
            if (getrlimit(I(1), &r) < 0) return -1;
            vecchio[0] = r.rlim_cur == ~0ul ? ~0ULL : (unsigned long long)r.rlim_cur;
            vecchio[1] = r.rlim_max == ~0ul ? ~0ULL : (unsigned long long)r.rlim_max;
        }
        if (nuovo) {
            r.rlim_cur = nuovo[0] == ~0ULL ? ~0ul : (unsigned long)nuovo[0];   /* RLIM_INFINITY */
            r.rlim_max = nuovo[1] == ~0ULL ? ~0ul : (unsigned long)nuovo[1];
            return setrlimit(I(1), &r);
        }
        return 0;
    }
    case __NR_getuid:          return getuid();
    case __NR_getgid:          return getgid();
    case __NR_geteuid:         return geteuid();
    case __NR_getegid:         return getegid();
    case __NR_setuid:          return setuid(U(0));
    case __NR_setgid:          return setgid(U(0));
    case __NR_setreuid:        return setreuid(U(0), U(1));
    case __NR_setregid:        return setregid(U(0), U(1));
    case __NR_getresuid:       return getresuid(P(0), P(1), P(2));
    case __NR_getresgid:       return getresgid(P(0), P(1), P(2));
    case __NR_setresuid:       return setresuid(U(0), U(1), U(2));
    case __NR_setresgid:       return setresgid(U(0), U(1), U(2));
    case __NR_getgroups:       return getgroups(I(0), P(1));
    case __NR_setgroups:       return setgroups(Z(0), P(1));
    case __NR_setpgid:         return setpgid(I(0), I(1));
    case __NR_getpgrp:         return getpgrp();
    case __NR_getpgid:         return getpgid(I(0));
    case __NR_setsid:          return setsid();
    case __NR_getsid:          return getsid(I(0));
    case __NR_sched_getaffinity: {  /* the call answers the bytes written, not 0 */
        long n = sysconf(83 /* _SC_NPROCESSORS_CONF */), b;

        if (sched_getaffinity(I(0), Z(1), P(2)) < 0) return -1;
        if (n < 1) n = 1;
        b = (long)((n + 8 * (long)sizeof(long) - 1) / (8 * (long)sizeof(long)) * sizeof(long));
        return b < (long)Z(1) ? b : (long)Z(1);
    }
    case __NR_sched_setaffinity: return sched_setaffinity(I(0), Z(1), P(2));
    case __NR_sched_get_priority_max: return sched_get_priority_max(I(0));
    case __NR_sched_get_priority_min: return sched_get_priority_min(I(0));
    case __NR_getpriority: {    /* the call answers 20 - nice: never negative */
        int r;

        errno = 0;
        r = getpriority(I(0), U(1));
        if (r == -1 && errno) return -1;
        return 20 - r;
    }
    case __NR_setpriority:     return setpriority(I(0), U(1), I(2));
    case __NR_eventfd:         return eventfd(U(0), 0);
    case __NR_eventfd2:        return eventfd(U(0), I(1));
    case __NR_epoll_create:    return epoll_create(I(0));
    case __NR_epoll_create1:   return epoll_create1(I(0));
    case __NR_epoll_ctl:       return epoll_ctl(I(0), I(1), I(2), P(3));
    case __NR_epoll_wait:      return epoll_wait(I(0), P(1), I(2), I(3));
    case __NR_getrandom:       return getrandom(P(0), Z(1), U(2));
    case __NR_memfd_create:    return memfd_create(S(0), U(1));
    case __NR_sysinfo:         return sysinfo(P(0));
    case __NR_statx:           return statx(I(0), S(1), I(2), U(3), P(4));
    case __NR_close_range:     return close_range(U(0), U(1), I(2));
    case __NR_copy_file_range: return copy_file_range(I(0), P(1), I(2), P(3), Z(4), U(5));
    case __NR_futex:           return lx_futex(P(0), I(1), I(2), a[3], P(4), I(5));
    case __NR_membarrier:      /* MEMBARRIER_CMD_QUERY: no command offered */
        if (I(0) == 0) return 0;
        errno = EINVAL;
        return -1;
    case __NR_socket:          return socket(I(0), I(1), I(2));
    case __NR_connect:         return connect(I(0), P(1), U(2));
    case __NR_accept4:         return accept4(I(0), P(1), P(2), I(3));
    case __NR_sendto:          return sendto(I(0), P(1), Z(2), I(3), P(4), U(5));
    case __NR_recvfrom:        return recvfrom(I(0), P(1), Z(2), I(3), P(4), P(5));
    case __NR_sendmsg:         return sendmsg(I(0), P(1), I(2));
    case __NR_recvmsg:         return recvmsg(I(0), P(1), I(2));
    case __NR_shutdown:        return shutdown(I(0), I(1));
    case __NR_bind:            return bind(I(0), P(1), U(2));
    case __NR_listen:          return listen(I(0), I(1));
    case __NR_getsockname:     return getsockname(I(0), P(1), P(2));
    case __NR_getpeername:     return getpeername(I(0), P(1), P(2));
    case __NR_socketpair:      return socketpair(I(0), I(1), I(2), P(3));
    case __NR_setsockopt:      return setsockopt(I(0), I(1), I(2), P(3), U(4));
    case __NR_getsockopt:      return getsockopt(I(0), I(1), I(2), P(3), P(4));
    case __NR_getcpu:          return getcpu(P(0), P(1));
    case __NR_prctl:           return prctl(I(0), a[1], a[2], a[3], a[4]);
    case __NR_seccomp: {       /* D42: op, flags, args - the kernel's own */
        int r = (int)_syscall3(SYS_SECCOMP, U(0), U(1), (uintptr_t)P(2));

        if (r < 0) { errno = -r; return -1; }
        return r;
    }
    case __NR_sigaltstack:     return sigaltstack(P(0), P(1));
    case __NR_times:           return (long)times(P(0));
    case __NR_getrusage:       return getrusage(I(0), P(1));
    case __NR_alarm:           return (long)alarm(U(0));
    case __NR_pause:           return pause();
    case __NR_sync:            sync(); return 0;
    case __NR_fallocate:       return fallocate(I(0), I(1), (off_t)a[2], (off_t)a[3]);
    case __NR_statfs:          return statfs(S(0), P(1));
    case __NR_fstatfs:         return fstatfs(I(0), P(1));
    case __NR_getdents64:      return getdents64(I(0), P(1), Z(2));    /* (0.395, D57) */
#if defined(__x86_64__)
    case __NR_mmap: {
        void *r = mmap(P(0), Z(1), I(2), I(3), I(4), a[5]);

        return r == (void *)-1 ? -1 : (long)r;
    }
    case __NR_stat:            return stat(S(0), P(1));
    case __NR_lstat:           return lstat(S(0), P(1));
    case __NR_fstat:           return fstat(I(0), P(1));
    case __NR_newfstatat:      return __exos_fstatat3(I(0), S(1), P(2), I(3));
    case __NR_fcntl:           return fcntl(I(0), I(1), a[2]);
    case __NR_select:          return select(I(0), P(1), P(2), P(3), P(4));
    case __NR_sendfile:        return sendfile(I(0), I(1), P(2), Z(3));
    case __NR_accept:          return accept(I(0), P(1), P(2));
#else
    case __NR_mmap2: {          /* the offset in pages of 4 KB */
        void *r = mmap64(P(0), Z(1), I(2), I(3), I(4), (off64_t)(unsigned long)a[5] << 12);

        return r == (void *)-1 ? -1 : (long)r;
    }
    case __NR_stat64:          return stat64(S(0), P(1));
    case __NR_lstat64:         return lstat64(S(0), P(1));
    case __NR_fstat64:         return fstat64(I(0), P(1));
    case __NR_fstatat64:       return __exos_fstatat64_3(I(0), S(1), P(2), I(3));
    case __NR_fcntl:
    case __NR_fcntl64:         return fcntl(I(0), I(1), a[2]);
    case __NR__newselect:      return select(I(0), P(1), P(2), P(3), P(4));
    case __NR_sendfile64: {     /* the offset is a 64-bit word */
        off64_t *p = P(2);
        off_t    o;
        long     r;

        if (!p) return sendfile(I(0), I(1), NULL, Z(3));
        o = (off_t)*p;
        r = sendfile(I(0), I(1), &o, Z(3));
        if (r >= 0) *p = o;
        return r;
    }
#endif
    }
#undef P
#undef S
#undef I
#undef U
#undef Z
    errno = ENOSYS;
    return -1;
}
