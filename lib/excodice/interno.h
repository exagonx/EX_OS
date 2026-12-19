/* =============================================================================
 * lib/excodice/interno.h - what the parts of excodice.so share
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! ONE LEXER FOR THE COLOURS AND THE INDEX. The highlighter and the index
 * cut a line into the same pieces: two lexers would disagree on where a
 * string ends, and the outline would list a name the colours call a comment.
 * ============================================================================= */
#ifndef EXCODICE_INTERNO_H
#define EXCODICE_INTERNO_H

#include "libc.h"
#include "excodice.h"

/* The roles exwin.so 0.048 added; an older exwin.h does not have them. */
#ifndef EX_CODE_VARIABLE
#define EX_CODE_VARIABLE   9
#define EX_CODE_OPERATOR  10
#define EX_CODE_TAG       11
#define EX_CODE_ATTRIBUTE 12
#define EX_CODE_CONSTANT  13
#endif

/* exwin.so 0.048, until its exwin.h is the one installed */
#ifndef EX_AREA_PRIMA
#define EX_AREA_PRIMA   0   /* before the area: return 1 and the key is consumed */
#define EX_AREA_DOPO    1   /* after the area took it */
#define EX_AREA_CLIC    2   /* a press in the area */
#define EX_AREA_SCELTA  3   /* a click on the box's row `tasto` */
typedef int (*ExAreaHook)(void *dato, ExWindow area, unsigned int tasto, int fase);
void ex_textarea_set_key_hook(ExWindow area, ExAreaHook fn, void *dato);
void ex_textarea_set_popup(ExWindow area, const char *const *voci, const unsigned char *ruoli,
                           unsigned int n, unsigned int scelta, unsigned int col);
void ex_textarea_set_tip(ExWindow area, const char *testo, unsigned int evid_da,
                         unsigned int evid_a, unsigned int col);
void ex_textarea_move_cursor(ExWindow area, unsigned int riga, unsigned int col);
#endif

/* A language, as the lexer needs it. */
typedef struct {
    int                id;
    const char        *nome;
    const char *const *chiavi;       /* keywords */
    const char *const *tipi;         /* built-in types */
    const char *const *costanti;     /* true, false, NULL... */
    const char *const *funzioni;     /* built-in functions with their signature: "Len(s As String) As Integer" */
    int   senza_maiuscole;           /* 1: names are the same in any case (FreeBASIC) */
    const char *riga_comm1, *riga_comm2;   /* line comments: "//", "#", "'" */
    const char *blocco_apri, *blocco_chiudi;
    int   blocco_annida;             /* Rust: comments nest */
    int   barra_inversa;             /* \" inside "..." */
    int   virgolette_doppie;         /* FreeBASIC: "" inside "..." */
    int   apice_carattere;           /* 'a' is a character (C, Java, Rust) */
    int   apice_stringa;             /* '...' is a string (PHP, JavaScript) */
    int   apice_commento;            /* ' starts a comment (FreeBASIC) */
    int   rem_commento;              /* REM starts a comment (FreeBASIC) */
    int   cancelletto;               /* # at the start of a line: the preprocessor (C, C++, FreeBASIC) */
    int   stringhe_su_righe;         /* a "..." can go on to the next line (Rust, PHP, JavaScript) */
    int   dollaro_variabile;         /* $name is a variable (PHP) */
    int   dollaro_finale;            /* Mid$ (FreeBASIC) */
    int   chiocciola;                /* @Annotation (Java) */
    int   attributi_rust;            /* #[...] and name! */
    int   testo_triplo;              /* """ text blocks (Java) */
} Lingua;

const Lingua *lingua_di(int id);
/* JavaScript, for <script> inside HTML and PHP pages. */
const Lingua *lingua_js(void);

/* The pieces of a line. */
#define P_SPAZIO      0
#define P_NOME        1
#define P_NUMERO      2
#define P_STRINGA     3
#define P_COMMENTO    4
#define P_PREPRO      5     /* "#define", "#include", "@Override", "#[derive(...)]" */
#define P_OPERATORE   6
#define P_SIMBOLO     7     /* ( ) [ ] { } , ; . */
#define P_VARIABILE   8     /* $name */
#define P_VITA        9     /* Rust's 'a */
#define P_FINE       10

/* The state a line ends in, for what goes on: low 4 bits the kind, high 4
 * bits a count (Rust's nested comment depth, a raw string's #'s). */
#define S_NORMALE     0
#define S_BLOCCO      1
#define S_STRINGA     2
#define S_GREZZA      3
#define S_TESTO3      4
#define S_APICE       5
#define S_TIPO(s)     ((s) & 0x0Fu)
#define S_CONTO(s)    (((s) >> 4) & 0x0Fu)
#define S_FAI(t, c)   (((t) & 0x0Fu) | (((c) & 0x0Fu) << 4))

typedef struct {
    int          tipo;      /* P_* */
    unsigned int da, a;     /* bytes [da, a) of the line */
} Pezzo;

/* The next piece of `riga` from *i, never past `fine`. *stato carries what
 * goes on across lines (S_*). `inizio_riga`: nothing but spaces before *i
 * (where # is the preprocessor). */
void pezzo_dopo(const Lingua *L, const char *riga, unsigned int fine,
                unsigned int *i, unsigned int *stato, Pezzo *p);

int  lettera(unsigned char c);      /* a letter, _, or a UTF-8 byte */
int  cifra(unsigned char c);
/* Is the word [p, p + n) in the NULL-terminated list? */
int  nella(const char *const *tab, const char *p, unsigned int n, int senza_maiuscole);
/* The same name, in any case for FreeBASIC. */
int  stesso_nome(const Lingua *L, const char *a, const char *b, unsigned int n);

/* The HTML pages: tags, attributes, and PHP's <?php ?> and <script> inside. */
unsigned int colora_html(const ExcColora *c, const char *riga, unsigned char *ruoli,
                         unsigned int stato, int php, unsigned char *zona);
/* `zona` (may be 0): what each byte is - the index reads PHP and JavaScript
 * apart from the page around them. */
#define Z_HTML    0
#define Z_PHP     1
#define Z_SCRIPT  2
#define Z_STYLE   3
/* The code languages, on [da, fine) of a line; used by colora_html for PHP
 * and <script> too. Returns the state at `fine`. */
unsigned int colora_codice(const Lingua *L, const ExcIndice *ix, const char *riga,
                           unsigned int da, unsigned int fine,
                           unsigned char *ruoli, unsigned int stato);

/* HTML's names, for the colours and the suggestions. */
extern const char *const html_tag[];
extern const char *const html_attributi[];

/* guida.c: a tag's, an attribute's, a CSS property's syntax and example
 * ("syntax\nexample"), 0 when unknown */
const char  *guida_tag(const char *nome, int *vuoto);
const char  *guida_attributo(const char *nome, int *booleano);
const char  *guida_css(const char *proprieta);
unsigned int css_proprieta_n(void);
const char  *css_proprieta(unsigned int i);
const char  *css_valori(const char *proprieta);
const char  *css_valori_tutti(void);

/* A growing string pool and the index's hash (indice.c). */
const ExcSimbolo *indice_cerca(const ExcIndice *ix, const char *nome, unsigned int lung);
/* The words of the text (identifiers seen), for the suggestions. */
unsigned int      indice_parole_n(const ExcIndice *ix);
const char       *indice_parola(const ExcIndice *ix, unsigned int i);
int               indice_lingua(const ExcIndice *ix);

#endif
