/* <sys/sysmacros.h> - major, minor, makedev (D40, 10 December 2026)
 *
 * glibc's encoding, the one statx and /proc's tty_nr already use: minor's
 * low 8 bits, major's 12 bits, minor's next 12 bits. dev_t is 32 bits
 * here, so glibc's upper halves never come in. GLib includes this as soon
 * as the libc has statx (HAVE_STATX in gio/glocalfileinfo.h), and the
 * build stopped dead on the missing file. */
#ifndef EXOS_SYS_SYSMACROS_H
#define EXOS_SYS_SYSMACROS_H
#include <sys/types.h>

static __inline__ unsigned int gnu_dev_major(dev_t d)
{
    return (unsigned int)((d >> 8) & 0xFFFu);
}

static __inline__ unsigned int gnu_dev_minor(dev_t d)
{
    return (unsigned int)((d & 0xFFu) | ((d >> 12) & 0xFFF00u));
}

static __inline__ dev_t gnu_dev_makedev(unsigned int ma, unsigned int mi)
{
    return (dev_t)(((ma & 0xFFFu) << 8) | (mi & 0xFFu) | ((mi & 0xFFF00u) << 12));
}

#define major(d)        gnu_dev_major(d)
#define minor(d)        gnu_dev_minor(d)
#define makedev(ma, mi) gnu_dev_makedev(ma, mi)

#endif
