/* =============================================================================
 * lib/include/sys/xattr.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Extended attributes, as Linux's (kernel 0.388, SYS_XATTR 303): stored on
 * ext2/3/4 in the format Linux and e2fsck read. Namespaces: user.* (the
 * file's permission bits; regular files and folders), trusted.* (root's),
 * security.* (anyone reads, root writes); system.* - POSIX ACLs - and every
 * other filesystem answer ENOTSUP. Values up to 64 KB, and what fits in one
 * block of the volume with the file's other attributes (else ENOSPC).
 * ============================================================================= */
#ifndef _SYS_XATTR_H
#define _SYS_XATTR_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XATTR_CREATE  1         /* fail with EEXIST if it is there */
#define XATTR_REPLACE 2         /* fail with ENODATA if it is not */

ssize_t getxattr(const char *path, const char *name, void *value, size_t size);
ssize_t lgetxattr(const char *path, const char *name, void *value, size_t size);
ssize_t fgetxattr(int fd, const char *name, void *value, size_t size);
int     setxattr(const char *path, const char *name, const void *value, size_t size, int flags);
int     lsetxattr(const char *path, const char *name, const void *value, size_t size, int flags);
int     fsetxattr(int fd, const char *name, const void *value, size_t size, int flags);
ssize_t listxattr(const char *path, char *list, size_t size);
ssize_t llistxattr(const char *path, char *list, size_t size);
ssize_t flistxattr(int fd, char *list, size_t size);
int     removexattr(const char *path, const char *name);
int     lremovexattr(const char *path, const char *name);
int     fremovexattr(int fd, const char *name);

#ifdef __cplusplus
}
#endif

#endif
