#!/usr/bin/env python3
# =============================================================================
# tools/linux-syscall-nr.py - Linux's system call numbers for syscall() (D45)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/linux-syscall-nr.py      writes lib/include/exos_linux_nr.h
#                                    and kernel/include/linux_nr.h
#
# Code ported from Linux calls syscall(SYS_futex, ...), syscall(__NR_gettid),
# and Chromium's sandbox, Rust, OpenJDK and GLib pass the numbers of their
# own architecture. lib/libc_linux.c answers them; this script copies the
# numbers from the kernel's headers on the build host (asm/unistd_32.h for
# i386, asm/unistd_64.h for x86_64), never by hand.
#
# ! ONLY THE NAMES lib/libc_linux.c ANSWERS get a number: `#ifdef SYS_x`
# in ported code then means "it works here", and code that has a fallback
# for a missing call takes it. A number not listed is ENOSYS, as a Linux
# built without that feature says. Add a name here AND a case there.
#
# kernel/include/linux_nr.h (D42) has EVERY number, as LNR_name: the
# seccomp filters see Linux's view of each EX-OS call
# (kernel/syscall/seccomp_linux.c), whatever the libc answers.
# =============================================================================
import os, re, sys

# the same call under the same name at 32 and at 64 bit
COMUNI = """read write open close poll lseek mprotect munmap ioctl readv writev
access pipe sched_yield msync madvise mincore dup dup2 nanosleep getpid
getppid gettid fork vfork execve exit_group wait4 waitid kill uname fcntl
flock fsync fdatasync truncate ftruncate getcwd chdir fchdir rename mkdir
rmdir link unlink symlink readlink chmod fchmod chown fchown lchown umask
gettimeofday getrlimit setrlimit prlimit64 getuid getgid setuid setgid
geteuid getegid setpgid getpgrp setsid getpgid getsid setreuid setregid
getgroups setgroups getresuid getresgid setresuid setresgid sched_getaffinity sched_setaffinity
sched_get_priority_max sched_get_priority_min clock_gettime clock_getres
clock_nanosleep openat mkdirat unlinkat renameat linkat symlinkat readlinkat
fchmodat fchownat faccessat faccessat2 utimensat pipe2 dup3 eventfd eventfd2
epoll_create epoll_create1 epoll_ctl epoll_wait getrandom memfd_create
sysinfo statx close_range copy_file_range futex membarrier socket connect
accept4 sendto recvfrom sendmsg recvmsg shutdown bind listen getsockname
getpeername socketpair setsockopt getsockopt getcpu getpriority setpriority
prctl sigaltstack times getrusage alarm pause sync mknod mknodat
fallocate statfs fstatfs pread64 pwrite64 seccomp getdents64""".split()
# what each architecture names its own way
SOLO32 = "mmap2 stat64 lstat64 fstat64 fstatat64 fcntl64 _newselect sendfile64".split()
SOLO64 = "mmap stat lstat fstat newfstatat select sendfile accept".split()

def leggi(nome):
    p = "/usr/include/x86_64-linux-gnu/asm/" + nome
    if not os.path.exists(p):
        p = "/usr/include/asm/" + nome
    t = {}
    for m in re.finditer(r"^#define __NR_(\w+)\s+(\d+)", open(p).read(), re.M):
        t[m.group(1)] = int(m.group(2))
    return t

def blocco(t, nomi):
    righe = []
    for n in nomi:
        if n not in t:
            sys.exit("%s: non c'e' nelle intestazioni del kernel" % n)
        righe.append("#define __NR_%-26s %d\n#define SYS_%-27s __NR_%s" % (n, t[n], n, n))
    return "\n".join(righe)

t32, t64 = leggi("unistd_32.h"), leggi("unistd_64.h")
uscita = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lib", "include", "exos_linux_nr.h")
with open(uscita, "w") as f:
    f.write("""/* lib/include/exos_linux_nr.h - WRITTEN BY tools/linux-syscall-nr.py, do
 * not edit. Linux's system call numbers that lib/libc_linux.c answers
 * through syscall(), copied from the kernel's asm/unistd_32.h and
 * unistd_64.h. Only #defines: lib/libc.c includes it too. */
#ifndef EXOS_LINUX_NR_H
#define EXOS_LINUX_NR_H
#if defined(__x86_64__)
%s
#else
%s
#endif
#endif
""" % (blocco(t64, COMUNI + SOLO64), blocco(t32, COMUNI + SOLO32)))
print("scritto", os.path.normpath(uscita), len(COMUNI) + len(SOLO64), "a 64 bit,", len(COMUNI) + len(SOLO32), "a 32")

def tutti(t):
    return "\n".join("#define LNR_%-24s %d" % (n, v) for n, v in sorted(t.items(), key=lambda x: x[1]))

kern = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "kernel", "include", "linux_nr.h")
with open(kern, "w") as f:
    f.write("""/* kernel/include/linux_nr.h - WRITTEN BY tools/linux-syscall-nr.py, do not
 * edit. Every Linux system call number of the architecture, for the seccomp
 * filters' view (kernel/syscall/seccomp_linux.c, D42). */
#ifndef LINUX_NR_H
#define LINUX_NR_H
#if defined(__x86_64__)
%s
#else
%s
#endif
#endif
""" % (tutti(t64), tutti(t32)))
print("scritto", os.path.normpath(kern), len(t64), "a 64 bit,", len(t32), "a 32")
