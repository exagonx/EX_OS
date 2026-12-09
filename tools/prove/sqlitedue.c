/* tools/prove/sqlitedue.c - two PROCESSES on one SQLite database in WAL mode
 * (kernel 0.388, D20a): the -shm is mapped MAP_SHARED for writing by both,
 * and each must see the other's commits. Parent and child insert N rows each
 * at the same time (busy_timeout); the child then waits to see all 2N; the
 * parent checks the count and integrity_check. Lines start with "SD ".
 * Usage: sqlitedue <directory> [N] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "sqlite3.h"

static int g_no;
/* c evaluated once: it may be a call */
#define CONTROLLA(c, ...) do { int c_ = !!(c); printf(c_ ? "SD ok   " : "SD MALE "); printf(__VA_ARGS__); if (!c_) g_no++; fflush(stdout); } while (0)

static sqlite3 *apri(const char *f)
{
    sqlite3 *db = NULL;

    if (sqlite3_open(f, &db) != SQLITE_OK) { printf("SD MALE open: %s\n", sqlite3_errmsg(db)); exit(2); }
    sqlite3_busy_timeout(db, 20000);
    sqlite3_exec(db, "PRAGMA journal_mode=WAL", NULL, NULL, NULL);
    return db;
}

static long conta(sqlite3 *db)
{
    sqlite3_stmt *s;
    long n = -1;

    if (sqlite3_prepare_v2(db, "SELECT count(*) FROM t", -1, &s, NULL) != SQLITE_OK) return -1;
    if (sqlite3_step(s) == SQLITE_ROW) n = sqlite3_column_int64(s, 0);
    sqlite3_finalize(s);
    return n;
}

static int inserisci(sqlite3 *db, const char *chi, int n)
{
    char q[160];
    int  i, rc, err = 0;

    for (i = 0; i < n; i++) {
        snprintf(q, sizeof(q), "INSERT INTO t(chi, v) VALUES('%s', %d)", chi, i);
        rc = sqlite3_exec(db, q, NULL, NULL, NULL);
        if (rc != SQLITE_OK) {
            if (err++ < 3) printf("SD MALE %s riga %d: %d %s\n", chi, i, sqlite3_extended_errcode(db), sqlite3_errmsg(db));
        }
    }
    return err;
}

int main(int argc, char **argv)
{
    char f[256], c;
    int  n = argc > 2 ? atoi(argv[2]) : 200, a[2], st = 0, figlio;
    sqlite3 *db;
    sqlite3_stmt *s;

    snprintf(f, sizeof(f), "%s/due.sqlite", argc > 1 ? argv[1] : "/disk");
    unlink(f);
    db = apri(f);
    CONTROLLA(sqlite3_exec(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, chi TEXT, v INT)", NULL, NULL, NULL) == SQLITE_OK,
              "tabella creata in WAL\n");
    if (pipe(a) != 0) return 2;
    figlio = fork();
    if (figlio == 0) {
        sqlite3 *d2 = apri(f);
        long     k = 0;
        int      giri;

        if (read(a[0], &c, 1) != 1) _exit(9);
        CONTROLLA(inserisci(d2, "figlio", n) == 0, "figlio: %d righe senza errori\n", n);
        for (giri = 0; giri < 600 && (k = conta(d2)) < 2L * n; giri++) usleep(100000);
        CONTROLLA(k == 2L * n, "figlio: vede tutte le %ld righe dei due processi\n", k);
        sqlite3_close(d2);
        _exit(g_no ? 1 : 0);
    }
    if (write(a[1], "x", 1) != 1) return 2;
    CONTROLLA(inserisci(db, "padre", n) == 0, "padre: %d righe senza errori\n", n);
    waitpid(figlio, &st, 0);
    CONTROLLA(st == 0, "il figlio finisce bene (%d)\n", st);
    CONTROLLA(conta(db) == 2L * n, "padre: %ld righe in tutto\n", conta(db));
    if (sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &s, NULL) == SQLITE_OK) {
        int r = sqlite3_step(s);

        CONTROLLA(r == SQLITE_ROW && !strcmp((const char *)sqlite3_column_text(s, 0), "ok"),
                  "integrity_check: %s\n", r == SQLITE_ROW ? (const char *)sqlite3_column_text(s, 0) : "?");
        sqlite3_finalize(s);
    }
    CONTROLLA(sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE)", NULL, NULL, NULL) == SQLITE_OK, "checkpoint\n");
    sqlite3_close(db);
    printf("SD FINE %s\n", g_no ? "CON ERRORI" : "TUTTO");
    return g_no ? 1 : 0;
}
