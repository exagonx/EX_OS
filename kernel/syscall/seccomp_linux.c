/* =============================================================================
 * kernel/syscall/seccomp_linux.c — the Linux view of an EX-OS call (D42)
 *
 * A seccomp filter is written in Linux's numbers and looks at Linux's
 * arguments (Firefox's policy: "openat with O_WRONLY goes to the broker",
 * "clone only with the thread flags"...). EX-OS enters with its own numbers
 * and sometimes its own layout, so each call is shown as the Linux call
 * that does the same thing, in the order Linux passes the arguments.
 *
 * ! A CALL IS ADDED HERE ONLY AFTER READING ITS sys_*: same order of the
 * arguments (or translated below), same meaning. An EX-OS call Linux has
 * no number for - IPC, drivers, the console - is SECCOMP_NR_EXOS + its own
 * number: outside every Linux table, so a policy's default takes it.
 * ============================================================================= */
#include "kernel.h"
#include "seccomp.h"
#include "syscall.h"
#include "linux_nr.h"
#include "sched.h"

#if defined(__x86_64__)
#define ARCH_QUI   AUDIT_ARCH_X86_64
#else
#define ARCH_QUI   AUDIT_ARCH_I386
#endif

/* the same arguments in the same order: only the number changes */
static int32_t numero(uint32_t num)
{
    switch (num) {
    case SYS_READ:        return LNR_read;
    case SYS_WRITE:       return LNR_write;
    case SYS_CLOSE:       return LNR_close;
    case SYS_DUP:         return LNR_dup;
    case SYS_DUP2:        return LNR_dup2;
    case SYS_GETPID:      return LNR_getpid;
    case SYS_GETPPID:     return LNR_getppid;
    case SYS_EXIT:        return LNR_exit_group;    /* the whole program */
    case SYS_THREAD_ESCI: return LNR_exit;          /* the thread */
    case SYS_SECCOMP:     return LNR_seccomp;       /* (op, flags, args) */
    case SYS_PRESA:       return LNR_socket;        /* (domain, type, protocol), the separate call at 32 too */
    case SYS_IOPERM:      return LNR_ioperm;        /* (from, num, on); iopl is (0, 65536, 1) */
    case SYS_GETDENTS64:  return LNR_getdents64;    /* (fd, buf, n), the same record (0.395) */
    case SYS_CHROOT:      return LNR_chroot;        /* (path), 0.397 */
    case SYS_ACCESS:      return LNR_access;        /* (path, mode), 0.397 */
    /* (path), (path, mode), (fd)... as Linux; the constants (O_*, PROT_*,
     * F_*, the ioctl requests) are Linux's values too, checked 10/12/2026 */
    case SYS_MUNMAP:      return LNR_munmap;        /* (addr, len) */
    case SYS_MPROTECT:    return LNR_mprotect;      /* (addr, len, prot) */
    case SYS_IOCTL:       return LNR_ioctl;         /* (fd, request, arg) */
    case SYS_POLL:        return LNR_poll;          /* (fds, n, ms) */
    case SYS_LSEEK:       return LNR_lseek;         /* (fd, off, whence) */
    case SYS_PREAD:       return LNR_pread64;       /* (fd, buf, n, pos) */
    case SYS_PWRITE:      return LNR_pwrite64;
    case SYS_FLOCK:       return LNR_flock;         /* (fd, how), 0.409 */
    case SYS_GETCWD:      return LNR_getcwd;        /* (buf, size) */
    case SYS_CHDIR:       return LNR_chdir;
    case SYS_RMDIR:       return LNR_rmdir;
    case SYS_UNLINK:      return LNR_unlink;
    case SYS_RENAME:      return LNR_rename;        /* (old, new) */
    case SYS_CHMOD:       return LNR_chmod;         /* (path, mode) */
    case SYS_FCHMOD:      return LNR_fchmod;        /* (fd, mode) */
    case SYS_FTRUNCATE:   return LNR_ftruncate;     /* (fd, len) */
    case SYS_TRUNCATE:    return LNR_truncate;      /* (path, len) */
    case SYS_FSYNC:       return LNR_fsync;
    case SYS_SYNC:        return LNR_sync;
    case SYS_UMASK:       return LNR_umask;
    case SYS_SCHED_YIELD: return LNR_sched_yield;
    case SYS_MSYNC:       return LNR_msync;         /* (addr, len, flags) */
    case SYS_RESIDENTI:   return LNR_mincore;       /* (addr, len, vec) */
    case SYS_INOTIFY_CREA:   return LNR_inotify_init1;     /* (flags): IN_* are O_* */
    case SYS_INOTIFY_GUARDA: return LNR_inotify_add_watch; /* (fd, path, mask) */
    case SYS_INOTIFY_TOGLI:  return LNR_inotify_rm_watch;  /* (fd, wd) */
    case SYS_EXEC:        return LNR_execve;        /* (path, argv, envp) */
    case SYS_TIME:        return LNR_time;          /* (out): a pointer, as time(2) */
    case SYS_PREAD64:     return LNR_pread64;       /* 0.408: Linux's registers on both */
    case SYS_PWRITE64:    return LNR_pwrite64;
#if defined(__x86_64__)
    case SYS_LLSEEK:      return LNR_lseek;
    case SYS_FTRUNCATE64: return LNR_ftruncate;
    case SYS_TRUNCATE64:  return LNR_truncate;
    case SYS_FSTAT:       return LNR_fstat;         /* (fd, st) */
    case SYS_FCNTL:       return LNR_fcntl;         /* (fd, cmd, arg) */
    case SYS_GETUID:      return LNR_getuid;
    case SYS_SETUID:      return LNR_setuid;
    case SYS_SETRESUID:   return LNR_setresuid;
    case SYS_GETRESUID:   return LNR_getresuid;
    case SYS_SETRESGID:   return LNR_setresgid;
    case SYS_GETRESGID:   return LNR_getresgid;
    case SYS_SETGROUPS:   return LNR_setgroups;     /* (n, list), 0.404 */
    case SYS_GETGROUPS:   return LNR_getgroups;
    case SYS_CHOWN:       return LNR_chown;         /* (path, uid, gid) */
    case SYS_SETPGID:     return LNR_setpgid;       /* L11 */
    case SYS_GETPGID:     return LNR_getpgid;
    case SYS_SETSID:      return LNR_setsid;
    case SYS_GETSID:      return LNR_getsid;
    case SYS_FCHOWN:      return LNR_fchown;
#else
    /* glibc at 32 bit calls the 64-bit-file and 32-bit-id ones: a policy
     * for i386 names those. fstat: glibc 2.41 goes fstatat64(fd, "",
     * AT_EMPTY_PATH) after statx's ENOSYS; fstat64 is the same act and the
     * one Firefox lets through without its broker (CASES_FOR_fstat) */
    case SYS_LLSEEK:      return LNR__llseek;
    case SYS_FTRUNCATE64: return LNR_ftruncate64;
    case SYS_TRUNCATE64:  return LNR_truncate64;
    case SYS_FSTAT:       return LNR_fstat64;
    case SYS_FCNTL:       return LNR_fcntl64;
    case SYS_GETUID:      return LNR_getuid32;
    case SYS_SETUID:      return LNR_setuid32;
    case SYS_SETRESUID:   return LNR_setresuid32;
    case SYS_GETRESUID:   return LNR_getresuid32;
    case SYS_SETRESGID:   return LNR_setresgid32;
    case SYS_GETRESGID:   return LNR_getresgid32;
    case SYS_SETGROUPS:   return LNR_setgroups32;
    case SYS_GETGROUPS:   return LNR_getgroups32;
    case SYS_CHOWN:       return LNR_chown32;
    case SYS_SETPGID:     return LNR_setpgid;       /* L11 */
    case SYS_GETPGID:     return LNR_getpgid;
    case SYS_SETSID:      return LNR_setsid;
    case SYS_GETSID:      return LNR_getsid;
    case SYS_FCHOWN:      return LNR_fchown32;
#endif
    }
    return -1;
}

/* an int the way Linux finds it in a register: 32 bits, zero-extended */
#define AT_FDCWD_L         0xFFFFFF9Cu      /* -100 */
#define AT_SYMLINK_NOF_L   0x100u
#define FUTEX_PRIVATO      128u
#define AF_UNIX_L          1u
#define SOCK_STREAM_L      1u
#define SOL_SOCKET_L       1u
#define SO_ACCEPTCONN_L    30u
#define MSG_DONTWAIT_L     0x40u
#define SIGSET_L           8u               /* the kernel sigset_t: 64 signals */
#define RLIMIT_NOFILE_L    ((uint32_t)FR_A1(f) >= 2u ? 1u : 7u)     /* 2, 3: FSIZE (0.409) */

/* the calls that carry a time: i386's glibc 2.41 tries the _time64 one
 * first (measured in Debian's libc.so.6: clock_gettime 403 before 265,
 * ppoll 414 before 309) and Firefox's CASES_FOR_* take either */
#if defined(__x86_64__)
#define LNR_T_clock_gettime   LNR_clock_gettime
#define LNR_T_futex           LNR_futex
#define LNR_T_ppoll           LNR_ppoll
#define LNR_T_sigtimedwait    LNR_rt_sigtimedwait
#define LNR_T_timer_settime   LNR_timer_settime
#define LNR_T_timer_gettime   LNR_timer_gettime
#define LNR_T_utimensat       LNR_utimensat
#define LNR_fstatat_L         LNR_newfstatat
#define LNR_statfs_L          LNR_statfs
#define LNR_fstatfs_L         LNR_fstatfs
#else
#define LNR_T_clock_gettime   LNR_clock_gettime64
#define LNR_T_futex           LNR_futex_time64
#define LNR_T_ppoll           LNR_ppoll_time64
#define LNR_T_sigtimedwait    LNR_rt_sigtimedwait_time64
#define LNR_T_timer_settime   LNR_timer_settime64
#define LNR_T_timer_gettime   LNR_timer_gettime64
#define LNR_T_utimensat       LNR_utimensat_time64
#define LNR_fstatat_L         LNR_fstatat64
#define LNR_statfs_L          LNR_statfs64
#define LNR_fstatfs_L         LNR_fstatfs64
#endif

static void zero_da(SeccompDati *d, int i)
{
    for (; i < 6; i++) d->args[i] = 0;
}

/* EX-OS's mode travels tagged (EXOS_MODO_DATO); Linux sees the bare bits,
 * 0 when the program gave none */
static uint64_t modo_linux(uint32_t m)
{
    return (m & EXOS_MODO_TAG) == EXOS_MODO_DATO ? (m & 07777u) : 0;
}

/* a struct the program handed over, copied if it is readable */
static int leggi_utente(uintptr_t a, void *dst, uint32_t n)
{
    if (a == 0 || !syscall_verify_ptr((const void *)a, n)) return 0;
    __builtin_memcpy(dst, (const void *)a, n);
    return 1;
}

void seccomp_vista(const InterruptFrame *f, uint32_t num, SeccompDati *d)
{
    int32_t n = numero(num);

    d->arch = ARCH_QUI;
    d->ip   = (uint64_t)FR_IP(f);
    d->args[0] = (uint64_t)FR_A1(f);
    d->args[1] = (uint64_t)FR_A2(f);
    d->args[2] = (uint64_t)FR_A3(f);
    d->args[3] = (uint64_t)FR_A4(f);
    d->args[4] = (uint64_t)FR_A5(f);
    d->args[5] = (uint64_t)FR_BP(f);
    d->nr = n >= 0 ? n : SECCOMP_NR_EXOS + (int32_t)num;

    switch (num) {
    case SYS_OPEN:
        /* (path, flags, mode): glibc 2.41's open() is openat(AT_FDCWD, ...)
         * at 32 and 64 bit (measured in Debian's libc.so.6) */
        d->nr = LNR_openat;
        d->args[3] = modo_linux((uint32_t)FR_A3(f));
        d->args[2] = (uint64_t)FR_A2(f);
        d->args[1] = (uint64_t)FR_A1(f);
        d->args[0] = AT_FDCWD_L;
        zero_da(d, 4);
        break;
    case SYS_MKDIR:
        /* (path, mode): mkdir 83 / 39 measured, the mode untagged */
        d->nr = LNR_mkdir;
        d->args[1] = modo_linux((uint32_t)FR_A2(f));
        zero_da(d, 2);
        break;
    case SYS_PIPE:
        /* (fds): glibc's pipe() is pipe2(fds, 0) at 32 and 64 (measured) */
        d->nr = LNR_pipe2;
        zero_da(d, 1);
        break;
    case SYS_STAT:
    case SYS_STATPERM:
        /* (path, st): glibc 2.41's stat() is fstatat(AT_FDCWD, path, st, 0):
         * newfstatat at 64; at 32 statx first, which Firefox answers ENOSYS
         * ("no broker support yet") so glibc goes on to fstatat64 - the call
         * that does the work, and the one the policy brokers */
        d->nr = LNR_fstatat_L;
        d->args[2] = (uint64_t)FR_A2(f);
        d->args[1] = (uint64_t)FR_A1(f);
        d->args[0] = AT_FDCWD_L;
        zero_da(d, 3);
        break;
    case SYS_STATAT:
        /* (dirfd, path, st, flags, size): newfstatat at 64, fstatat64 at
         * 32 with the same four arguments; the size is EX-OS's (0.395) */
        d->nr = LNR_fstatat_L;
        zero_da(d, 4);
        break;
    case SYS_THREAD_CREA:
        /* (entry, arg): glibc's pthread_create is clone with these flags -
         * VM FS FILES SIGHAND THREAD SYSVSEM SETTLS PARENT_SETTID
         * CHILD_CLEARTID, exactly what Firefox's ClonePolicy requires
         * (clone3 it answers ENOSYS and glibc falls back to clone) */
        d->nr = LNR_clone;
        d->args[0] = 0x003D0F00u;
        zero_da(d, 1);
        break;
    case SYS_SPAWN:
        /* posix_spawn: clone(CLONE_VM | CLONE_VFORK | SIGCHLD), then execve
         * in the child - one EX-OS call, judged by its first half */
        d->nr = LNR_clone;
        d->args[0] = 0x00004111u;
        zero_da(d, 1);
        break;
    case SYS_THREAD_ATTENDI:
        /* (tid, &code): pthread_join sleeps on the thread's tid word,
         * FUTEX_WAIT shared (the kernel's CLEARTID wakes it) */
        d->nr = LNR_futex;
        d->args[2] = d->args[0];
        d->args[0] = 0;
        d->args[1] = 0;
        zero_da(d, 3);
        break;
    case SYS_ATTESA_DORMI:
    case SYS_ATTESA_DORMI_COMUNE: {
        /* (addr, value, ms; 0 = for ever): FUTEX_WAIT; with a time glibc
         * waits FUTEX_WAIT_BITSET to an absolute time, bitset all ones */
        uint64_t priv = num == SYS_ATTESA_DORMI ? FUTEX_PRIVATO : 0;

        if ((uint32_t)FR_A3(f) == 0) {
            d->nr = LNR_futex;
            d->args[1] = 0 | priv;
            zero_da(d, 3);
        } else {
            d->nr = LNR_T_futex;
            d->args[1] = 9 | priv;
            zero_da(d, 3);
            d->args[5] = 0xFFFFFFFFu;
        }
        break;
    }
    case SYS_ATTESA_SVEGLIA:
    case SYS_ATTESA_SVEGLIA_COMUNE:
        /* (addr, how many; 0 = all): FUTEX_WAKE, all = INT_MAX as glibc */
        d->nr = LNR_futex;
        d->args[2] = (uint32_t)FR_A2(f) ? (uint64_t)(uint32_t)FR_A2(f) : 0x7FFFFFFFu;
        d->args[1] = 1 | (num == SYS_ATTESA_SVEGLIA ? FUTEX_PRIVATO : 0);
        zero_da(d, 3);
        break;
    case SYS_SEG_AZIONE:
        /* (sig, act, old): rt_sigaction(sig, act, old, 8) */
        d->nr = LNR_rt_sigaction;
        d->args[3] = SIGSET_L;
        zero_da(d, 4);
        break;
    case SYS_SEG_MASCHERA:
        /* (how, set, old) as rt_sigprocmask; how = PENDENTI is sigpending */
        if ((uint32_t)FR_A1(f) == SEG_MASCHERA_PENDENTI) {
            d->nr = LNR_rt_sigpending;
            d->args[0] = (uint64_t)FR_A3(f);
            d->args[1] = SIGSET_L;
            zero_da(d, 2);
        } else {
            d->nr = LNR_rt_sigprocmask;
            d->args[3] = SIGSET_L;
            zero_da(d, 4);
        }
        break;
    case SYS_SEG_RITORNO:
        d->nr = LNR_rt_sigreturn;
        zero_da(d, 0);
        break;
    case SYS_SEG_PILA:
        d->nr = LNR_sigaltstack;            /* (new, old) */
        zero_da(d, 2);
        break;
    case SYS_SEG_ATTENDI:
        /* (set, ms, &sig): rt_sigtimedwait(set, NULL, timeout, 8) */
        d->nr = LNR_T_sigtimedwait;
        d->args[1] = d->args[2] = 0;
        d->args[3] = SIGSET_L;
        zero_da(d, 4);
        break;
    case SYS_SEG_ATTENDI_INFO:
        /* (set by value, ms, info): rt_sigtimedwait(set, info, timeout, 8) */
        d->nr = LNR_T_sigtimedwait;
        d->args[1] = (uint64_t)FR_A3(f);
        d->args[0] = d->args[2] = 0;
        d->args[3] = SIGSET_L;
        zero_da(d, 4);
        break;
    case SYS_SEG_SOSPENDI:
        d->nr = LNR_rt_sigsuspend;          /* (mask, 8) */
        d->args[1] = SIGSET_L;
        zero_da(d, 2);
        break;
    case SYS_PPOLL:
        /* (fds, n, ms, mask): ppoll(fds, n, timeout, mask, 8) */
        d->nr = LNR_T_ppoll;
        d->args[2] = 0;
        d->args[4] = SIGSET_L;
        d->args[5] = 0;
        break;
    case SYS_SOCKETPAIR:
        /* (fds, O_NONBLOCK|O_CLOEXEC): socketpair(AF_UNIX, SOCK_STREAM |
         * flags, 0, fds) - SOCK_NONBLOCK/CLOEXEC are the O_ bits.
         * ! THE SOCKET CALLS ARE THE SEPARATE ONES AT 32 BIT TOO: Debian's
         * i386 glibc enters through socketcall (102, measured), and Firefox's
         * policy unpacks socketcall into these same calls when the kernel has
         * them (UnpackSocketcallOrAllow) - judged the same, by value */
        d->nr = LNR_socketpair;
        d->args[3] = d->args[0];
        d->args[1] = SOCK_STREAM_L | ((uint32_t)FR_A2(f) & 0x80800u);
        d->args[0] = AF_UNIX_L;
        d->args[2] = 0;
        zero_da(d, 4);
        break;
    case SYS_UNIX_MANDA:
    case SYS_UNIX_RICEVI: {
        /* (fd, &UnixMsg): sendmsg/recvmsg(fd, msg, flags); the flags are
         * what a policy reads (Firefox: MsgFlagsAllowed) */
        UnixMsg m;

        d->nr = num == SYS_UNIX_MANDA ? LNR_sendmsg : LNR_recvmsg;
        d->args[2] = (leggi_utente((uintptr_t)FR_A2(f), &m, sizeof m) &&
                      (m.flags & UNIX_NONBLOCCA)) ? MSG_DONTWAIT_L : 0;
        d->args[1] = 0;
        zero_da(d, 3);
        break;
    }
    case SYS_UNIX_PRESA: {
        /* (what, fd, a, b): one EX-OS call for the named unix sockets; the
         * name is sun_path, so a sockaddr_un is 2 bytes longer */
        uint64_t fd = (uint64_t)FR_A2(f), a = (uint64_t)FR_A3(f), b = (uint64_t)FR_A4(f);

        zero_da(d, 0);
        switch ((uint32_t)FR_A1(f)) {
        case UNIXP_CREA:
            d->nr = LNR_socket;
            d->args[0] = AF_UNIX_L; d->args[1] = SOCK_STREAM_L | (fd & 0x80800u);
            break;
        case UNIXP_LEGA:     d->nr = LNR_bind;    d->args[0] = fd; d->args[2] = b + 2; break;
        case UNIXP_CONNETTI: d->nr = LNR_connect; d->args[0] = fd; d->args[2] = b + 2; break;
        case UNIXP_ASCOLTA:  d->nr = LNR_listen;  d->args[0] = fd; d->args[1] = a; break;
        case UNIXP_ACCETTA:  d->nr = LNR_accept4; d->args[0] = fd; d->args[3] = a & 0x80800u; break;
        case UNIXP_NOME:     d->nr = LNR_getsockname; d->args[0] = fd; break;
        case UNIXP_PARI:     d->nr = LNR_getpeername; d->args[0] = fd; break;
        case UNIXP_SPEGNI:   d->nr = LNR_shutdown; d->args[0] = fd; d->args[1] = a; break;
        case UNIXP_ASCOLTA_E:
            d->nr = LNR_getsockopt;
            d->args[0] = fd; d->args[1] = SOL_SOCKET_L; d->args[2] = SO_ACCEPTCONN_L;
            break;
        default:
            d->nr = SECCOMP_NR_EXOS + (int32_t)num;
            d->args[0] = (uint64_t)FR_A1(f); d->args[1] = fd; d->args[2] = a; d->args[3] = b;
        }
        break;
    }
    case SYS_SCARTA:
        /* (addr, len): madvise(addr, len, MADV_DONTNEED) */
        d->nr = LNR_madvise;
        d->args[2] = 4;
        zero_da(d, 3);
        break;
    case SYS_MKNOD:
        /* (path, mode): glibc's mknod/mkfifo are mknodat(AT_FDCWD, path,
         * mode, 0) (measured) */
        d->nr = LNR_mknodat;
        d->args[2] = (uint32_t)FR_A2(f) & 0xFFFFu;
        d->args[1] = (uint64_t)FR_A1(f);
        d->args[0] = AT_FDCWD_L;
        zero_da(d, 3);
        break;
    case SYS_XATTR: {
        /* (&XattrChiesta): the twelve calls, by op, descriptor and link */
        static const int32_t per_op[4][3] = {     /* fd, path, path no-follow */
            { LNR_fgetxattr,    LNR_getxattr,    LNR_lgetxattr },
            { LNR_fsetxattr,    LNR_setxattr,    LNR_lsetxattr },
            { LNR_flistxattr,   LNR_listxattr,   LNR_llistxattr },
            { LNR_fremovexattr, LNR_removexattr, LNR_lremovexattr },
        };
        XattrChiesta c;

        zero_da(d, 0);
        if (!leggi_utente((uintptr_t)FR_A1(f), &c, sizeof c) || c.op > 3) break;
        d->nr = per_op[c.op][c.fd >= 0 ? 0 : (c.segui ? 1 : 2)];
        d->args[0] = c.fd >= 0 ? (uint64_t)(uint32_t)c.fd : c.percorso;
        if (c.op == 2) {
            d->args[1] = c.buf; d->args[2] = c.dim;
        } else {
            d->args[1] = c.nome;
            if (c.op != 3) { d->args[2] = c.buf; d->args[3] = c.dim; }
            if (c.op == 1) d->args[4] = c.flags;
        }
        break;
    }
    case SYS_TIMER: {
        /* (op, id, &TimerChiesta): timer_create(clock, sevp, &id) and the
         * four that take the id */
        uint64_t id = (uint64_t)FR_A2(f);
        TimerChiesta t;

        zero_da(d, 0);
        switch ((uint32_t)FR_A1(f)) {
        case TIMER_CREA:
            d->nr = LNR_timer_create;
            if (leggi_utente((uintptr_t)FR_A3(f), &t, sizeof t))
                d->args[0] = (uint32_t)t.orologio;
            break;
        case TIMER_IMPOSTA:  d->nr = LNR_T_timer_settime; d->args[0] = id; break;
        case TIMER_LEGGI:    d->nr = LNR_T_timer_gettime; d->args[0] = id; break;
        case TIMER_SUPERI:   d->nr = LNR_timer_getoverrun; d->args[0] = id; break;
        case TIMER_CANCELLA: d->nr = LNR_timer_delete; d->args[0] = id; break;
        default:   /* TIMER_ATTENDI: the libc's SIGEV_THREAD guard, EX-OS's own */
            d->nr = SECCOMP_NR_EXOS + (int32_t)num;
            d->args[0] = (uint64_t)FR_A1(f); d->args[1] = id; d->args[2] = (uint64_t)FR_A3(f);
        }
        break;
    }
    case SYS_TEMPO_CPU: {
        /* (pid, whole process, out): clock_gettime of a CPU clock - the
         * caller's own ids, or Linux's encoding of another's (~pid << 3 |
         * 2 for a process, | 6 for a thread), which Firefox checks */
        uint32_t pid = (uint32_t)FR_A1(f), tutto = (uint32_t)FR_A2(f);

        d->nr = LNR_T_clock_gettime;
        if (pid == 0) d->args[0] = tutto ? 2 : 3;
        else          d->args[0] = (uint32_t)((~pid << 3) | (tutto ? 2u : 6u));
        zero_da(d, 1);
        break;
    }
    case SYS_UPTIME:
        /* the libc's CLOCK_MONOTONIC */
        d->nr = LNR_T_clock_gettime;
        d->args[0] = 1;
        zero_da(d, 1);
        break;
    case SYS_SHMFD_CREA:
        /* (O_CLOEXEC or 0): memfd_create(name, MFD_CLOEXEC) */
        d->nr = LNR_memfd_create;
        d->args[1] = ((uint32_t)FR_A1(f) & 0x80000u) ? 1 : 0;
        d->args[0] = 0;
        zero_da(d, 2);
        break;
    case SYS_PRIORITA:
        /* (pid, nice or SOLO_LEGGI): get/setpriority(PRIO_PROCESS, pid[, nice]) */
        d->args[2] = (uint64_t)FR_A2(f);
        d->args[1] = (uint64_t)FR_A1(f);
        d->args[0] = 0;
        if ((uint32_t)FR_A2(f) == PRIORITA_SOLO_LEGGI) {
            d->nr = LNR_getpriority;
            zero_da(d, 2);
        } else {
            d->nr = LNR_setpriority;
            zero_da(d, 3);
        }
        break;
    case SYS_CPU_AFFINITA: {
        /* (op, pid, set, words): sched_get/setaffinity(pid, bytes, set),
         * getcpu for AFF_QUI; reserving processors is EX-OS's own */
        uint32_t op = (uint32_t)FR_A1(f);
        uint64_t pid = (uint64_t)FR_A2(f), set = (uint64_t)FR_A3(f), w = (uint64_t)FR_A4(f);

        zero_da(d, 0);
        if (op == AFF_LEGGI || op == AFF_SCRIVI) {
            d->nr = op == AFF_LEGGI ? LNR_sched_getaffinity : LNR_sched_setaffinity;
            d->args[0] = pid; d->args[1] = w * 4; d->args[2] = set;
        } else if (op == AFF_QUI) {
            d->nr = LNR_getcpu;
        } else {
            d->nr = SECCOMP_NR_EXOS + (int32_t)num;
            d->args[0] = op; d->args[1] = pid; d->args[2] = set; d->args[3] = w;
        }
        break;
    }
    case SYS_VLEGGI:
    case SYS_VSCRIVI: {
        /* (fd, pieces, n, low, high): the position is ~0 ~0 for readv and
         * writev, which have none */
        uint64_t fd = (uint64_t)FR_A1(f), v = (uint64_t)FR_A2(f), n = (uint64_t)FR_A3(f);
        uint32_t lo = (uint32_t)FR_A4(f), hi = (uint32_t)FR_A5(f);
        int      sua = lo == 0xFFFFFFFFu && hi == 0xFFFFFFFFu;

        zero_da(d, 0);
        d->nr = num == SYS_VLEGGI ? (sua ? LNR_readv : LNR_preadv) : (sua ? LNR_writev : LNR_pwritev);
        d->args[0] = fd; d->args[1] = v; d->args[2] = n;
        if (!sua) { d->args[3] = lo; d->args[4] = hi; }
        break;
    }
    case SYS_FD_LIMITE: {
        /* (0 read / 1 set, &FdLimite): RLIMIT_NOFILE. setrlimit is
         * prlimit64(0, res, new, NULL) at 32 and 64; getrlimit prlimit64 at
         * 64 and ugetrlimit(res, old) at 32 (measured) */
        uint64_t p = (uint64_t)FR_A2(f);

        zero_da(d, 0);
        if ((uint32_t)FR_A1(f) & 1u) {
            d->nr = LNR_prlimit64;
            d->args[1] = RLIMIT_NOFILE_L; d->args[2] = p;
        } else {
#if defined(__x86_64__)
            d->nr = LNR_prlimit64;
            d->args[1] = RLIMIT_NOFILE_L; d->args[3] = p;
#else
            d->nr = LNR_ugetrlimit;
            d->args[0] = RLIMIT_NOFILE_L; d->args[1] = p;
#endif
        }
        break;
    }
    case SYS_COLLEGAMENTO: {
        /* (op, a, b, c): readlink, symlink, link, and lstat as
         * fstatat(AT_FDCWD, path, st, AT_SYMLINK_NOFOLLOW) */
        uint32_t op = (uint32_t)FR_A1(f);
        uint64_t a = (uint64_t)FR_A2(f), b = (uint64_t)FR_A3(f), c = (uint64_t)FR_A4(f);

        zero_da(d, 0);
        switch (op) {
        case COLL_READLINK: d->nr = LNR_readlink; d->args[0] = a; d->args[1] = b; d->args[2] = c; break;
        case COLL_SYMLINK:  d->nr = LNR_symlink;  d->args[0] = a; d->args[1] = b; break;
        case COLL_LINK:     d->nr = LNR_link;     d->args[0] = a; d->args[1] = b; break;
        case COLL_LSTAT:
            d->nr = LNR_fstatat_L;
            d->args[0] = AT_FDCWD_L; d->args[1] = a; d->args[2] = b; d->args[3] = AT_SYMLINK_NOF_L;
            break;
        default:
            d->nr = SECCOMP_NR_EXOS + (int32_t)num;
            d->args[0] = op; d->args[1] = a; d->args[2] = b; d->args[3] = c;
        }
        break;
    }
    case SYS_STATFS: {
        /* (path or NULL, fd, out): statfs(path, buf) / fstatfs(fd, buf); at
         * 32 the 64-bit ones with the struct's size (84) in the middle */
        uint64_t path = (uint64_t)FR_A1(f), fd = (uint64_t)FR_A2(f), out = (uint64_t)FR_A3(f);

        /* (0.395, D57) with VFS_SPAZIO_LINUX the buffer is Linux's struct, and
         * what a broker writes there the libc reads; an older libc's VfsSpazio
         * would not be: then the filter decides, the broker should not answer */
        zero_da(d, 0);
        d->nr = path ? LNR_statfs_L : LNR_fstatfs_L;
        d->args[0] = path ? path : fd;
#if defined(__x86_64__)
        d->args[1] = out;
#else
        d->args[1] = 84; d->args[2] = out;
#endif
        break;
    }
    case SYS_TEMPI: {
        /* (path or NULL, fd, times): utimensat(AT_FDCWD or fd, path, times, 0) */
        uint64_t path = (uint64_t)FR_A1(f), fd = (uint64_t)FR_A2(f);

        zero_da(d, 0);
        d->nr = LNR_T_utimensat;
        d->args[0] = path ? AT_FDCWD_L : fd;
        d->args[1] = path;
        break;
    }
    case SYS_PROC_GRUPPO:
        /* (0): the caller's tgid is getpid(); another's is EX-OS's own */
        if ((uint32_t)FR_A1(f) == 0) {
            d->nr = LNR_getpid;
            zero_da(d, 0);
        }
        break;
    case SYS_SBRK: {
        /* (increment): Linux's brk(new end) */
        Process *io = proc_get_current();

        d->nr = LNR_brk;
        d->args[0] = io ? (uint64_t)(uint32_t)(io->heap_end + (int32_t)FR_A1(f)) : 0;
        d->args[1] = d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
        break;
    }
    case SYS_WAITPID:
    case SYS_ATTENDI_UNIX:
        /* (pid, status, options): glibc's waitpid is wait4(pid, status,
         * options, NULL) at 32 bit too (2.41 measured) */
        d->nr = LNR_wait4;
        d->args[3] = d->args[4] = d->args[5] = 0;
        break;
    case SYS_FORK:
        /* glibc's fork is clone(SIGCHLD | CLONE_CHILD_SETTID |
         * CLONE_CHILD_CLEARTID, 0, ...): what a Linux policy judges
         * (Chromium answers EPERM to those flags in a sandboxed process) */
        d->nr = LNR_clone;
        d->args[0] = 0x01200011u;
        d->args[1] = d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
        break;
    case SYS_SLEEP:
    case SYS_DORMI:
        /* (ms): nanosleep(req, rem), whose pointers no policy reads */
        d->nr = LNR_nanosleep;
        d->args[0] = d->args[1] = d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
        break;
    case SYS_RANDOM:
        /* (buf, n): getrandom(buf, n, 0) */
        d->nr = LNR_getrandom;
        d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
        break;
    case SYS_EVENTFD:
        /* (initval, flags): eventfd2 */
        d->nr = LNR_eventfd2;
        d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
        break;
    case SYS_MMAP: {
        /* (&MmapParams): Linux passes the six by value - mmap at 64 bit,
         * mmap2 at 32 (the offset in pages) */
        const MmapParams *m = (const MmapParams *)(uintptr_t)FR_A1(f);

        if (m != NULL && syscall_verify_ptr(m, sizeof(MmapParams))) {
            d->args[0] = m->addr;  d->args[1] = m->length; d->args[2] = m->prot;
            d->args[3] = m->flags;
#if defined(__x86_64__)
            d->args[4] = (uint32_t)m->fd;   /* an int in glibc: the top half 0 (measured) */
            d->args[5] = m->offset;
#else
            d->args[4] = (uint32_t)m->fd;
            d->args[5] = m->offset >> 12;
#endif
        } else d->args[0] = d->args[1] = d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
#if defined(__x86_64__)
        d->nr = LNR_mmap;
#else
        d->nr = LNR_mmap2;
#endif
        break;
    }
    case SYS_SEG_MANDA: {
        /* (who, sig): 0 is the calling thread (raise, pthread_kill of
         * itself), a thread of the same program is pthread_kill - Linux's
         * tgkill(tgid, tid, sig) for both; anybody else is kill(pid, sig) */
        Process *io = proc_get_current();
        uint32_t chi = (uint32_t)FR_A1(f);
        Process *q = chi ? proc_get_by_pid(chi) : io;

        if (io != NULL && q != NULL && q->state != PROC_UNUSED && q->tgid == io->tgid &&
            (chi == 0 || q->pid != q->tgid)) {
            d->nr = LNR_tgkill;
            d->args[0] = io->tgid; d->args[1] = q->pid; d->args[2] = (uint64_t)FR_A2(f);
            d->args[3] = d->args[4] = d->args[5] = 0;
        } else {
            d->nr = LNR_kill;
            d->args[2] = d->args[3] = d->args[4] = d->args[5] = 0;
        }
        break;
    }
    case SYS_SEG_CODA: {
        /* (pid, sig, &SegCoda): kill, sigqueue or pthread_sigqueue by its
         * si_code (SI_USER 0, SI_QUEUE -1, SI_TKILL -6) */
        const int32_t *codice = (const int32_t *)(uintptr_t)FR_A3(f);
        int32_t        c = 0;
        Process       *io = proc_get_current();

        if (codice != NULL && syscall_verify_ptr(codice, sizeof(int32_t))) c = *codice;
        if (c == 0) {
            d->nr = LNR_kill;
            d->args[2] = 0;
        } else if (c == -6 && io != NULL) {
            d->nr = LNR_rt_tgsigqueueinfo;  /* (tgid, tid, sig, info) */
            d->args[3] = d->args[2];
            d->args[2] = d->args[1];
            d->args[1] = d->args[0];
            d->args[0] = io->tgid;
        } else {
            d->nr = LNR_rt_sigqueueinfo;    /* (pid, sig, info) */
        }
        if (d->nr != LNR_rt_tgsigqueueinfo) d->args[3] = 0;
        d->args[4] = d->args[5] = 0;
        break;
    }
    }
}
