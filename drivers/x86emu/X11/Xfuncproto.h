/* drivers/x86emu/X11/Xfuncproto.h - the one macro of X11's Xfuncproto.h that
 * x86emu uses (debug.h, regs.h): its value as xorgproto defines it for GCC. */
#ifndef _XFUNCPROTO_H_
#define _XFUNCPROTO_H_
#define _X_ATTRIBUTE_PRINTF(x, y) __attribute__((__format__(__printf__, x, y)))
#endif
