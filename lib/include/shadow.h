/* =============================================================================
 * lib/include/shadow.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <shadow.h> — the password hashes, for the servers that check a password
 * (vsftpd, voce 189). They are in /boot/ombra, "nome:sale:impronta", root
 * only (login and lib/exuser write it). An entry becomes
 *
 *     sp_namp = nome    sp_pwdp = "$exos$sale$impronta"    the rest -1
 *
 * and crypt(password, sp_pwdp) gives back sp_pwdp when the password is
 * right, as with Linux's /etc/shadow. sgetspent and fgetspent also read
 * Linux's nine-field lines; putspent writes each kind in its own form.
 * lib/libc_crypt.c.
 * ============================================================================= */

#ifndef EXOS_SHADOW_H
#define EXOS_SHADOW_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

struct spwd {
    char *sp_namp;              /* the user's name */
    char *sp_pwdp;              /* the hash, for crypt() */
    long  sp_lstchg;            /* days since 1970 of the last change, -1 not set */
    long  sp_min;
    long  sp_max;
    long  sp_warn;
    long  sp_inact;
    long  sp_expire;
    unsigned long sp_flag;
};

struct spwd *getspnam(const char *nome);
struct spwd *getspent(void);
void         setspent(void);
void         endspent(void);
struct spwd *fgetspent(FILE *f);
struct spwd *sgetspent(const char *riga);
int          putspent(const struct spwd *sp, FILE *f);
int getspnam_r(const char *nome, struct spwd *sp, char *buf, size_t dim, struct spwd **risultato);
int getspent_r(struct spwd *sp, char *buf, size_t dim, struct spwd **risultato);
int fgetspent_r(FILE *f, struct spwd *sp, char *buf, size_t dim, struct spwd **risultato);
int sgetspent_r(const char *riga, struct spwd *sp, char *buf, size_t dim, struct spwd **risultato);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_SHADOW_H */
