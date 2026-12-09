/* <sys/sendfile.h> - one descriptor into another (D29; libc_jdk.c) */
#ifndef EXOS_SYS_SENDFILE_H
#define EXOS_SYS_SENDFILE_H
#include "../libc.h"
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
ssize_t sendfile(int fuori, int dentro, off_t *pos, size_t quanti);
#ifdef __cplusplus
}
#endif
#endif
