/* <linux/audit.h> - only the architecture codes a seccomp filter checks
 * (seccomp_data.arch, D42). Linux's values. */
#ifndef _UAPI_LINUX_AUDIT_H_
#define _UAPI_LINUX_AUDIT_H_
#include <linux/types.h>

#ifndef EM_386
#define EM_386                  3
#endif
#ifndef EM_X86_64
#define EM_X86_64               62
#endif
#define __AUDIT_ARCH_64BIT      0x80000000
#define __AUDIT_ARCH_LE         0x40000000
#define AUDIT_ARCH_I386         (EM_386 | __AUDIT_ARCH_LE)
#define AUDIT_ARCH_X86_64       (EM_X86_64 | __AUDIT_ARCH_64BIT | __AUDIT_ARCH_LE)
#endif
