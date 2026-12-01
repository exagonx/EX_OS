/* =============================================================================
 * <execinfo.h> - backtrace, the calls on the stack (voce 144, 1/12/2026)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * glibc's three functions, as LibreOffice's sal uses them for its crash and
 * debug reports. A 64-bit port: the unwinder of libgcc (the .eh_frame
 * tables), right with -fomit-frame-pointer too. A 32-bit port (SJLJ libgcc)
 * and the system's own programs: the chain of frame pointers, checked
 * against the thread's stack - complete only for code built with
 * -fno-omit-frame-pointer, and never a fault.
 * backtrace_symbols writes glibc's form: file(symbol+0xoff) [0xaddr].
 * ============================================================================= */
#ifndef EXOS_EXECINFO_H
#define EXOS_EXECINFO_H
#ifdef __cplusplus
extern "C" {
#endif
int    backtrace(void **buffer, int size);
char **backtrace_symbols(void *const *buffer, int size);
void   backtrace_symbols_fd(void *const *buffer, int size, int fd);
#ifdef __cplusplus
}
#endif
#endif
