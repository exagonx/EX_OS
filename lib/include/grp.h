/* =============================================================================
 * lib/include/grp.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <grp.h> — i gruppi, come li chiede il codice POSIX.
 *
 * Nessun file dei gruppi: ogni utente di /boot/utenti (vedi <pwd.h>) ha un
 * gruppo col suo nome e il suo gid, e nessun altro membro. Senza il file,
 * solo getgrgid(getgid()), col nome di $USER.
 * ============================================================================= */

#ifndef EXOS_GRP_H
#define EXOS_GRP_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

struct group {
    char  *gr_name;
    char  *gr_passwd;
    gid_t  gr_gid;
    char **gr_mem;
};

struct group *getgrgid(gid_t gid);
struct group *getgrnam(const char *nome);
int getgroups(int dim, gid_t elenco[]);
/* the _r forms write into the caller's buffer, ERANGE when it is short (1/12/2026) */
int getgrgid_r(gid_t gid, struct group *gr, char *buf, size_t dim, struct group **ris);
int getgrnam_r(const char *nome, struct group *gr, char *buf, size_t dim, struct group **ris);
/* every user's group in turn, as getpwent */
struct group *getgrent(void);
void setgrent(void);
void endgrent(void);
int getgrouplist(const char *utente, gid_t gruppo, gid_t *gruppi, int *quanti);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_GRP_H */
