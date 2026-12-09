/* =============================================================================
 * lib/include/exos_ambiente.h - the environment of every session (voce 170)
 *
 * The user, 7 December 2026: "non si puo' creare l'environment variable nel
 * file di configurazione di ex_os quello che carica all'avvio di ogni
 * utente?" - Glade from the menu lacked what a shell would have had.
 *
 *     /boot/ambiente.cfg    the whole machine (root's, like /etc/environment)
 *     ~/.ambiente           the user's, read after: it wins
 *
 * login (console, telnetd, sshd) and accesso (the desktop, then pm and all
 * it starts) read both before the user's first program is born.
 *
 * One NOME=valore per line; '#' starts a comment line; "valore" or 'valore'
 * lose their quotes; $NOME and ${NOME} take what is already set (PATH=
 * $PATH:/exos/bin). NOTHING IS RUN: no $(...), no backquotes - a variable
 * file, not a script, so a broken line cannot stop a login.
 *
 * ! THE USER'S FILE IS READ BY ROOT (login and accesso are root until the
 * spawn): only a regular file owned by that user, not a link - else
 * "~/.ambiente -> /boot/ombra" would put the password hashes into the
 * user's environment. Checked with lstat and again on the open file.
 * ============================================================================= */
#ifndef EXOS_AMBIENTE_H
#define EXOS_AMBIENTE_H

#define AMBIENTE_SISTEMA   "/boot/ambiente.cfg"
#define AMBIENTE_UTENTE    ".ambiente"
#define AMBIENTE_MAX       16384         /* bigger than any sane file */

/* $NOME / ${NOME} from the environment into out (out NULL: only counts);
 * returns the length the value needs, without its '\0' */
static size_t ambiente_espandi(const char *v, char *out)
{
    size_t n = 0;

    while (*v) {
        if (*v == '$' && (v[1] == '{' || v[1] == '_' ||
                          (v[1] >= 'A' && v[1] <= 'Z') || (v[1] >= 'a' && v[1] <= 'z'))) {
            char        nome[64];
            size_t      k = 0;
            int         graffa = v[1] == '{';
            const char *val;

            v += graffa ? 2 : 1;
            while ((*v == '_' || (*v >= 'A' && *v <= 'Z') || (*v >= 'a' && *v <= 'z') ||
                    (*v >= '0' && *v <= '9')) && k + 1 < sizeof(nome))
                nome[k++] = *v++;
            nome[k] = '\0';
            if (graffa && *v == '}') v++;
            val = getenv(nome);
            if (val) {
                size_t l = strlen(val);
                if (out) memcpy(out + n, val, l);
                n += l;
            }
            continue;
        }
        if (out) out[n] = *v;
        n++; v++;
    }
    if (out) out[n] = '\0';
    return n;
}

/* One file. uid < 0: the system's (root's, read as it is); else the user's,
 * read only if it is a regular file of that uid. Returns the variables set,
 * -1 if the file is not there or not acceptable. */
static int ambiente_carica(const char *percorso, long uid)
{
    struct stat st, st2;
    char       *testo, *riga, *dopo;
    int         fd, quante = 0;
    long        letti;

    if (lstat(percorso, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
    if (uid >= 0 && (long)st.st_uid != uid) return -1;
    if (st.st_size <= 0 || st.st_size > AMBIENTE_MAX) return -1;
    fd = open(percorso, O_RDONLY);
    if (fd < 0) return -1;
    if (fstat(fd, &st2) != 0 || st2.st_ino != st.st_ino || st2.st_uid != st.st_uid) {
        close(fd);
        return -1;              /* swapped between the two looks */
    }
    testo = (char *)malloc((size_t)st.st_size + 1);
    if (!testo) { close(fd); return -1; }
    letti = (long)read(fd, testo, (size_t)st.st_size);
    close(fd);
    if (letti < 0) { free(testo); return -1; }
    testo[letti] = '\0';

    for (riga = testo; riga && *riga; riga = dopo) {
        char  *uguale, *v, *fine, *valore;
        size_t l;

        dopo = strchr(riga, '\n');
        if (dopo) *dopo++ = '\0';
        l = strlen(riga);
        if (l && riga[l - 1] == '\r') riga[--l] = '\0';
        while (*riga == ' ' || *riga == '\t') riga++;
        if (*riga == '#' || *riga == '\0') continue;
        if (strncmp(riga, "export ", 7) == 0) riga += 7;    /* a sh habit */
        uguale = strchr(riga, '=');
        if (!uguale || uguale == riga) continue;
        *uguale = '\0';
        for (v = riga; *v; v++)
            if (!(*v == '_' || (*v >= 'A' && *v <= 'Z') || (*v >= 'a' && *v <= 'z') ||
                  (v != riga && *v >= '0' && *v <= '9'))) break;
        if (*v) continue;                                   /* not a name */
        v = uguale + 1;
        fine = v + strlen(v);
        while (fine > v && (fine[-1] == ' ' || fine[-1] == '\t')) *--fine = '\0';
        if (fine - v >= 2 && (*v == '"' || *v == '\'') && fine[-1] == *v) {
            if (*v == '\'') {                               /* as sh: literal */
                fine[-1] = '\0';
                setenv(riga, v + 1, 1);
                quante++;
                continue;
            }
            fine[-1] = '\0';
            v++;
        }
        /* no ceiling: as long as the value grows (a PATH of many folders) */
        valore = (char *)malloc(ambiente_espandi(v, NULL) + 1);
        if (!valore) continue;
        ambiente_espandi(v, valore);
        setenv(riga, valore, 1);
        free(valore);
        quante++;
    }
    free(testo);
    return quante;
}

/* The system's file, then the user's in casa. */
static void ambiente_sessione(const char *casa, long uid)
{
    char p[512];

    (void)ambiente_carica(AMBIENTE_SISTEMA, -1);
    if (casa && *casa) {
        snprintf(p, sizeof(p), "%s/%s", casa, AMBIENTE_UTENTE);
        (void)ambiente_carica(p, uid);
    }
}

#endif
