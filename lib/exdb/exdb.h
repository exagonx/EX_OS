/* =============================================================================
 * exdb.h - data for the grid: one interface, a provider per kind of source
 * (voce 141, step 3, the user's choices of 30 November 2026)
 *
 * A program opens a source by an address; the part before ':' picks the
 * provider:
 *
 *     mariadb://host[:port]/database      MariaDB or MySQL (libmariadb.so.3,
 *                                         opened when first needed: group
 *                                         [mariadb-connector] of netupdate)
 *     csv:/path/file.csv                  a text file, first line the names
 *
 * Any other name is looked for as /exwin/lib/exdb_<name>.so (or on the CD),
 * which exports `const ExDbProvider exdb_provider`: a new kind of source is a
 * library of its own, nothing to change here.
 *
 * ! THE PASSWORD STAYS OUT OF THE PROGRAM (the user's choice): ex_db_open_profile
 * reads it from $HOME/.config/exdb/<name>.cfg,
 *
 *     url = mariadb://127.0.0.1/negozio
 *     user = cassa
 *     password = ...
 *
 * and refuses a file that others can read. ex_db_open with the three strings
 * is there for who asks them at start.
 *
 * Then a grid takes the rows of a table or of a SELECT:
 *
 *     ExDb *db = ex_db_open_profile("negozio");
 *     if (!db || ex_grid_bind(Griglia1, db, "articoli") != 0) ...ex_db_error(db)
 *     ...the user writes in the cells...
 *     ex_grid_save(Griglia1);   0 = written, > 0 rows changed meanwhile by
 *                               someone else (not written), -1 = error
 *
 * Columns, types and widths come from the source; the key columns
 * (PRIMARY KEY) say which record a row is. A source without a key, or a
 * SELECT over more than one table, is read only: ex_grid_save says so.
 * No fixed number of rows, columns or open sources.
 * ============================================================================= */
#ifndef EXDB_H
#define EXDB_H

#include "exwin.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ExDb ExDb;

/* Rows as the providers give them and take them. cella[r * ncol + c] is a
 * string, or 0 for NULL. tipo[c] is an EX_GRID_* value, chiave[c] 1 for a
 * column of the key, larg[c] a width in characters (0 = unknown). */
typedef struct {
    unsigned int  ncol, nrig;
    char        **nome;
    int          *tipo, *chiave, *larg;
    char        **cella;
    char         *tabella;      /* the one table the rows come from, or 0 */
} ExDbRows;

/* One change for a provider's save: the row as read (0 for a new row) and
 * as it is now (0 for a deleted row). */
typedef struct {
    unsigned int prima;         /* row index in the read ExDbRows + 1, 0 = new */
    char       **dopo;          /* ncol strings (0 = NULL), or 0 = deleted */
    unsigned char *cambiata;    /* ncol flags: which cells changed */
} ExDbChange;

/* What a provider is. Every function gets the error buffer to fill. */
typedef struct {
    const char *nome;           /* "mariadb", "csv", ... */
    void *(*apri)(const char *dove, const char *utente, const char *parola,
                  char *err, unsigned int max);
    int   (*leggi)(void *h, const char *sorgente, ExDbRows *out,
                   char *err, unsigned int max);
    /* writes all the changes or none; returns 0, the number of rows changed
     * meanwhile by someone else (nothing written), or -1 */
    int   (*salva)(void *h, const char *sorgente, const ExDbRows *letto,
                   const ExDbChange *mod, unsigned int nmod,
                   char *err, unsigned int max);
    int   (*esegui)(void *h, const char *comando, char *err, unsigned int max);   /* may be 0 */
    void  (*chiudi)(void *h);
} ExDbProvider;

ExDb       *ex_db_open(const char *url, const char *user, const char *password);
ExDb       *ex_db_open_profile(const char *name);
const char *ex_db_error(const ExDb *db);       /* after a failure; "" if none */
const char *ex_db_last_error(void);            /* when open returned 0 */
int         ex_db_exec(ExDb *db, const char *command);     /* SQL for mariadb */
void        ex_db_close(ExDb *db);             /* unbinds its grids too */

/* Rows without a grid: free with ex_db_rows_free. */
int         ex_db_query(ExDb *db, const char *source, ExDbRows *out);
void        ex_db_rows_free(ExDbRows *r);

/* The grid. source = a table name or a SELECT. */
int         ex_grid_bind(ExWindow grid, ExDb *db, const char *source);
int         ex_grid_refresh(ExWindow grid);
int         ex_grid_save(ExWindow grid);
void        ex_grid_unbind(ExWindow grid);
ExDb       *ex_grid_db(ExWindow grid);         /* 0 if not bound */

#ifdef __cplusplus
}
#endif
#endif
