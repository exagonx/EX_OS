'' =============================================================================
'' crt/exos/wchar.bi — i tipi larghi di EX-OS, per FreeBASIC
''
'' Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
'' SPDX-License-Identifier: GPL-2.0-or-later
'' =============================================================================
'' Serve a crt/wchar.bi, che subito dopo l'inclusione di piattaforma usa
'' wint_t e mbstate_t: senza questo file quei due nomi non esisterebbero e
'' l'errore parlerebbe di btowc, non della loro assenza.
'' =============================================================================

#ifndef __crt_exos_wchar_bi__
#define __crt_exos_wchar_bi__

#include once "crt/stddef.bi"

'' typedef int wint_t;
type wint_t as long

#define WEOF (-1)
'' (1/12/2026) MB_CUR_MAX is a call, as in lib/include/libc.h: 1 in the
'' locale "C", 4 after setlocale with "C.UTF-8".
extern "C"
declare function __ctype_get_mb_cur_max() as uinteger
end extern
#define MB_CUR_MAX __ctype_get_mb_cur_max()

'' The state of a conversion: in UTF-8, a character cut between two calls.
type mbstate_t
	__st as long
end type

#endif '' __crt_exos_wchar_bi__
