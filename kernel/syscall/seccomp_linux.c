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
    case SYS_OPEN:        return LNR_open;          /* (path, flags, mode) */
    case SYS_CLOSE:       return LNR_close;
    case SYS_DUP:         return LNR_dup;
    case SYS_DUP2:        return LNR_dup2;
    case SYS_GETPID:      return LNR_getpid;
    case SYS_GETPPID:     return LNR_getppid;
    case SYS_EXIT:        return LNR_exit_group;    /* the whole program */
    case SYS_THREAD_ESCI: return LNR_exit;          /* the thread */
    case SYS_SECCOMP:     return LNR_seccomp;       /* (op, flags, args) */
    /* (path), (path, mode), (fd)... as Linux; the constants (O_*, PROT_*,
     * F_*, the ioctl requests) are Linux's values too, checked 10/12/2026 */
    case SYS_MUNMAP:      return LNR_munmap;        /* (addr, len) */
    case SYS_MPROTECT:    return LNR_mprotect;      /* (addr, len, prot) */
    case SYS_IOCTL:       return LNR_ioctl;         /* (fd, request, arg) */
    case SYS_POLL:        return LNR_poll;          /* (fds, n, ms) */
    case SYS_LSEEK:       return LNR_lseek;         /* (fd, off, whence) */
    case SYS_PREAD:       return LNR_pread64;       /* (fd, buf, n, pos) */
    case SYS_PWRITE:      return LNR_pwrite64;
    case SYS_GETCWD:      return LNR_getcwd;        /* (buf, size) */
    case SYS_CHDIR:       return LNR_chdir;
    case SYS_MKDIR:       return LNR_mkdir;         /* (path, mode) */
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
    case SYS_PIPE:        return LNR_pipe;          /* (fds[2]) */
    case SYS_SCHED_YIELD: return LNR_sched_yield;
    case SYS_EXEC:        return LNR_execve;        /* (path, argv, envp) */
    case SYS_TIME:        return LNR_time;          /* (out): a pointer, as time(2) */
#if defined(__x86_64__)
    case SYS_STAT:        return LNR_stat;          /* (path, st) */
    case SYS_FSTAT:       return LNR_fstat;         /* (fd, st) */
    case SYS_FCNTL:       return LNR_fcntl;         /* (fd, cmd, arg) */
    case SYS_GETUID:      return LNR_getuid;
    case SYS_SETUID:      return LNR_setuid;
    case SYS_CHOWN:       return LNR_chown;         /* (path, uid, gid) */
    case SYS_FCHOWN:      return LNR_fchown;
#else
    /* glibc at 32 bit calls the 64-bit-file and 32-bit-id ones: a policy
     * for i386 names those */
    case SYS_STAT:        return LNR_stat64;
    case SYS_FSTAT:       return LNR_fstat64;
    case SYS_FCNTL:       return LNR_fcntl64;
    case SYS_GETUID:      return LNR_getuid32;
    case SYS_SETUID:      return LNR_setuid32;
    case SYS_CHOWN:       return LNR_chown32;
    case SYS_FCHOWN:      return LNR_fchown32;
#endif
    }
    return -1;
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
        /* (pid, status, options): glibc's waitpid - wait4(pid, status,
         * options, NULL) at 64 bit, the old waitpid call at 32 */
#if defined(__x86_64__)
        d->nr = LNR_wait4;
#else
        d->nr = LNR_waitpid;
#endif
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
            d->args[4] = (uint64_t)(int64_t)m->fd;   /* a long in glibc: -1 sign-extended */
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
