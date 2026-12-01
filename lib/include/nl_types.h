/* =============================================================================
 * <nl_types.h> - nl_item, the key of nl_langinfo (voce 144, 1/12/2026)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Only the type: EX-OS has no message catalogues (catopen), so nothing of
 * them is declared - a program that tests for catopen finds it missing.
 * ============================================================================= */
#ifndef EXOS_NL_TYPES_H
#define EXOS_NL_TYPES_H
typedef int nl_item;
#endif
