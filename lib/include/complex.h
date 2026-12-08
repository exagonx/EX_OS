/* =============================================================================
 * lib/include/complex.h - C99 complex numbers (voce 161, GTK 4)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The functions are openlibm's, in libm.a and libm.so.4 since August 2026
 * (tools/openlibm-exos): all 66, double, float and long double, at 32 and
 * 64 bit. Only the header was missing. As for math.h: what is declared
 * here is in libm and wants -lm.
 *
 * ! GCC'S <tgmath.h> NEEDS THEM ALL DECLARED: its macros name the real and
 * the complex function of each family (__builtin_tgmath), and GTK 4's
 * renderer includes it for real math only - "complex.h: No such file".
 * ============================================================================= */
#ifndef _COMPLEX_H
#define _COMPLEX_H

#define complex     _Complex
#define _Complex_I  (__extension__ 1.0iF)
#undef  I
#define I           _Complex_I

#define CMPLX(x, y)  __builtin_complex ((double) (x), (double) (y))
#define CMPLXF(x, y) __builtin_complex ((float) (x), (float) (y))
#define CMPLXL(x, y) __builtin_complex ((long double) (x), (long double) (y))

#ifdef __cplusplus
extern "C" {
#endif

#define EXOS_COMPLESSE(T, s)                                    \
    T _Complex cacos##s(T _Complex z);                          \
    T _Complex casin##s(T _Complex z);                          \
    T _Complex catan##s(T _Complex z);                          \
    T _Complex ccos##s(T _Complex z);                           \
    T _Complex csin##s(T _Complex z);                           \
    T _Complex ctan##s(T _Complex z);                           \
    T _Complex cacosh##s(T _Complex z);                         \
    T _Complex casinh##s(T _Complex z);                         \
    T _Complex catanh##s(T _Complex z);                         \
    T _Complex ccosh##s(T _Complex z);                          \
    T _Complex csinh##s(T _Complex z);                          \
    T _Complex ctanh##s(T _Complex z);                          \
    T _Complex cexp##s(T _Complex z);                           \
    T _Complex clog##s(T _Complex z);                           \
    T          cabs##s(T _Complex z);                           \
    T _Complex cpow##s(T _Complex z, T _Complex w);             \
    T _Complex csqrt##s(T _Complex z);                          \
    T          carg##s(T _Complex z);                           \
    T          cimag##s(T _Complex z);                          \
    T _Complex conj##s(T _Complex z);                           \
    T _Complex cproj##s(T _Complex z);                          \
    T          creal##s(T _Complex z);

EXOS_COMPLESSE(double, )
EXOS_COMPLESSE(float, f)
EXOS_COMPLESSE(long double, l)
#undef EXOS_COMPLESSE

#ifdef __cplusplus
}
#endif

#endif /* _COMPLEX_H */
