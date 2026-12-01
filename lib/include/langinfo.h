/* =============================================================================
 * <langinfo.h> - nl_langinfo, what the locale says (voce 144, 1/12/2026)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * LibreOffice (sal/osl/unx/nlsupport.cxx) reads CODESET to know how the
 * system's bytes become Unicode: environment, file names, command line.
 * EX-OS has the one locale "C" (lib/libc_gnu.c): the answers are POSIX's C
 * locale, and CODESET is ISO-8859-1 because in this libc a byte IS the
 * character of the same number (mbrtowc, libc.h): byte 0xE8 is U+00E8.
 * The item numbers are glibc's (category << 16 | index), so a program built
 * for Linux that stored one keeps the meaning.
 * ============================================================================= */
#ifndef EXOS_LANGINFO_H
#define EXOS_LANGINFO_H
#include <nl_types.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct __exos_locale *locale_t;   /* as <locale.h> */

#define EXOS_NL(cat, i) (((cat) << 16) | (i))
/* glibc's category numbers inside the key (not this libc's LC_*):
 * CTYPE 0, NUMERIC 1, TIME 2, MONETARY 4, MESSAGES 5 */
enum {
    ABDAY_1 = EXOS_NL(2, 0), ABDAY_2, ABDAY_3, ABDAY_4, ABDAY_5, ABDAY_6, ABDAY_7,
    DAY_1, DAY_2, DAY_3, DAY_4, DAY_5, DAY_6, DAY_7,
    ABMON_1, ABMON_2, ABMON_3, ABMON_4, ABMON_5, ABMON_6,
    ABMON_7, ABMON_8, ABMON_9, ABMON_10, ABMON_11, ABMON_12,
    MON_1, MON_2, MON_3, MON_4, MON_5, MON_6,
    MON_7, MON_8, MON_9, MON_10, MON_11, MON_12,
    AM_STR, PM_STR, D_T_FMT, D_FMT, T_FMT, T_FMT_AMPM,
    ERA, __ERA_YEAR, ERA_D_FMT, ALT_DIGITS, ERA_D_T_FMT, ERA_T_FMT
};
enum { CODESET = EXOS_NL(0, 14) };
enum { RADIXCHAR = EXOS_NL(1, 0), THOUSEP };
#define DECIMAL_POINT RADIXCHAR
#define THOUSANDS_SEP THOUSEP
enum { CRNCYSTR = EXOS_NL(4, 15) };
enum { YESEXPR = EXOS_NL(5, 0), NOEXPR, YESSTR, NOSTR };
/* each name also a macro of itself, as glibc: LibreOffice's nlsupport.cxx
 * tests #if !defined(CODESET) and would pick glibc's _NL_CTYPE_CODESET_NAME */
#define CODESET   CODESET
#define RADIXCHAR RADIXCHAR
#define THOUSEP   THOUSEP
#define CRNCYSTR  CRNCYSTR
#define YESEXPR   YESEXPR
#define NOEXPR    NOEXPR
#define D_T_FMT   D_T_FMT
#define D_FMT     D_FMT
#define T_FMT     T_FMT

char *nl_langinfo(nl_item item);
char *nl_langinfo_l(nl_item item, locale_t l);
#ifdef __cplusplus
}
#endif
#endif
