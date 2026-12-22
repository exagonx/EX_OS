/* =============================================================================
 * lib/include/crypt.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <crypt.h> — crypt() and crypt_r() (voce 189). The hash is picked by the
 * setting's prefix:
 *
 *     $exos$salt$           EX-OS's /boot/ombra: SHA-256 of "salt:password"
 *     $6$[rounds=N$]salt$   SHA-512-crypt, Linux's default
 *     $5$[rounds=N$]salt$   SHA-256-crypt
 *     $1$salt$              MD5-crypt
 *
 * Any other method gives "*0" (or "*1" for the setting "*0") and EINVAL,
 * as libxcrypt does: never equal to a stored hash. struct crypt_data has
 * libxcrypt's size. lib/libc_crypt.c.
 * ============================================================================= */

#ifndef EXOS_CRYPT_H
#define EXOS_CRYPT_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CRYPT_OUTPUT_SIZE    384
#define CRYPT_MAX_PASSPHRASE_SIZE 512
#define CRYPT_DATA_INTERNAL_SIZE  30720

struct crypt_data {
    char output[CRYPT_OUTPUT_SIZE];
    char setting[CRYPT_OUTPUT_SIZE];
    char input[CRYPT_MAX_PASSPHRASE_SIZE];
    char reserved[767];
    char initialized;
    char internal[CRYPT_DATA_INTERNAL_SIZE];
};

char *crypt_r(const char *chiave, const char *impostazione, struct crypt_data *d);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_CRYPT_H */
