/* <sys/endian.h> - the BSDs' name for the byte order (D58, 17 December 2026)
 *
 * alsa-lib's sound/type_compat.h takes it on every system that is not
 * Linux or Solaris, and wants __BYTE_ORDER and bswap_16/32 from it; the BSDs
 * also give the htole/be names, which <endian.h> already has here. */
#ifndef EXOS_SYS_ENDIAN_H
#define EXOS_SYS_ENDIAN_H
#include <endian.h>
#include <byteswap.h>
#endif
