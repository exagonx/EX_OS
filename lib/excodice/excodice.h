/* =============================================================================
 * lib/excodice/excodice.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * /exwin/lib/excodice.so - what an editor knows about source code (voce 185)
 *
 * The user, 17 December 2026: the list of functions, variables, pointers and
 * classes on the left with a click that goes there, line numbers, colours for
 * C, C++, FreeBASIC, Java, Rust, PHP and HTML chosen by the file's extension,
 * a box that suggests what was already defined while typing, and the
 * parameters of a function when its parenthesis opens - "in una libreria che
 * sara' condivisa anche con ex-ide". ExEditor and EX-IDE link this.
 *
 * Three parts, each usable alone:
 *
 *   the language   excodice_lingua() from a file name, excodice_colora()
 *                  as the text area's highlighter (exwin.so's hook)
 *   the index      excodice_indice_*(): every name the text defines, with
 *                  its kind, line, type and parameters, the included files'
 *                  names too (they are not shown in the outline)
 *   the helper     excodice_aiuto_*(): hooked on a text area, it opens the
 *                  suggestion box and the parameter tip by itself
 *
 * ! IT IS NOT A COMPILER. The index reads shapes: `int *p;` is a pointer,
 * `foo(...) {` a function. A macro that hides a declaration hides it from
 * here too. It is what Visual Basic's and Geany's lists do, and it is fast:
 * a 5000-line header is read in a few milliseconds.
 * ============================================================================= */
#ifndef EXCODICE_H
#define EXCODICE_H

#include "exwin.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The languages. 0 is plain text: no colours, no index, no helper. */
#define EXC_TESTO      0
#define EXC_C          1
#define EXC_CPP        2
#define EXC_FREEBASIC  3
#define EXC_JAVA       4
#define EXC_RUST       5
#define EXC_PHP        6
#define EXC_HTML       7
#define EXC_LINGUE     8

/* The language of a file, from its extension (.c .h .cpp .cc .cxx .hpp .hh
 * .bas .bi .java .rs .php .phtml .htm .html .xhtml, case ignored); a .h is C.
 * EXC_TESTO for anything else. */
int         excodice_lingua(const char *nome_file);
/* "C", "C++", "FreeBASIC", "Java", "Rust", "PHP", "HTML", "Testo". */
const char *excodice_lingua_nome(int lingua);

/* The kinds of names in the index. */
#define EXC_FUNZIONE   1    /* a function or method with its body */
#define EXC_PROTOTIPO  2    /* a declaration without a body (Declare, a C prototype) */
#define EXC_VARIABILE  3
#define EXC_PUNTATORE  4    /* a variable that is a pointer (or a reference) */
#define EXC_CLASSE     5    /* struct, class, union, Type, trait, interface */
#define EXC_TIPO       6    /* typedef, type alias */
#define EXC_COSTANTE   7    /* #define, Const, enum values, const */
#define EXC_CAMPO      8    /* a field of a class or struct */
#define EXC_MACRO      9    /* a macro with parameters */

typedef struct {
    const char  *nome;
    const char  *tipo;      /* "int *", "As Integer Ptr", "Vec<u8>"... ("" if unknown) */
    const char  *firma;     /* "int somma(int a, int b)" for what takes arguments, else "" */
    const char  *padre;     /* the class or struct it belongs to, "" at top level */
    int          specie;    /* EXC_* */
    unsigned int riga;      /* from 0; in the file it comes from */
    unsigned int col;       /* byte, from 0 */
    unsigned int riga_fine; /* a function's or class's closing line (= riga for the rest) */
    unsigned int ambito;    /* a local's function: its index + 1 (0 at top level) */
    int          locale;    /* inside a function: completion only, not in the outline */
    int          esterno;   /* from an included file: completion and tips only */
    const char  *file;      /* the included file it comes from ("" for the text itself) */
} ExcSimbolo;

typedef struct ExcIndice ExcIndice;

ExcIndice  *excodice_indice_nuovo(void);
void        excodice_indice_libera(ExcIndice *ix);
/* Reads the text of a text area (every line) as language `lingua`. `cartella`
 * is the file's folder, for #include "x.h" (0 = the current one). Included
 * files are read once and kept while their date and size stay the same.
 * Returns the number of names, -1 without memory. */
int         excodice_indice_area(ExcIndice *ix, int lingua, ExWindow area,
                                 const char *cartella);
/* The same from lines in memory. */
int         excodice_indice_righe(ExcIndice *ix, int lingua,
                                  const char *const *righe, unsigned int n,
                                  const char *cartella);
unsigned int       excodice_indice_n(const ExcIndice *ix);
const ExcSimbolo  *excodice_indice_voce(const ExcIndice *ix, unsigned int i);
/* The first name `nome` (the document's before the included files'), or 0. */
const ExcSimbolo  *excodice_indice_trova(const ExcIndice *ix, const char *nome,
                                         unsigned int lung);
/* How many times the index was made: a cheap "has it changed". */
unsigned int       excodice_indice_giro(const ExcIndice *ix);

/* The highlighter, to pass to ex_textarea_set_highlighter with an ExcColora
 * as `dato`. With an index the names it knows get their colours: variables,
 * fields, types, constants - which no rule on one line can tell. */
typedef struct {
    int        lingua;
    ExcIndice *ix;          /* may be 0 */
} ExcColora;

unsigned int excodice_colora(void *dato, const char *riga,
                             unsigned char *ruoli, unsigned int stato);

/* The helper. Hooked on a text area (ex_textarea_set_key_hook), it shows:
 *   - while a name is typed, the box of what starts with it - the index's
 *     names, the language's keywords, the words of the text; Up/Down choose,
 *     Enter or Tab writes it, Esc closes, it closes by itself when nothing
 *     matches; Ctrl+Space opens it on demand
 *   - after "x." "x->" "x::" the fields and methods of x's type
 *   - after a function's "(" its parameters, the current one marked, until
 *     the parenthesis closes
 * excodice_aiuto_lingua() changes the language and index (a tab changed or a
 * file was saved under another name); 0 as index turns the helper off. */
typedef struct ExcAiuto ExcAiuto;

ExcAiuto *excodice_aiuto_attacca(ExWindow area, int lingua, ExcIndice *ix);
void      excodice_aiuto_lingua(ExcAiuto *a, int lingua, ExcIndice *ix);
void      excodice_aiuto_chiudi(ExcAiuto *a);   /* closes the box and the tip */
void      excodice_aiuto_stacca(ExcAiuto *a);

/* The outline: fills a tree control (exwin "tree") with the document's names
 * in groups - Classi, Funzioni, Variabili, Puntatori, Costanti, Tipi - each
 * item's data is index + 1. Groups the user closed stay closed. */
void excodice_albero(ExWindow albero, const ExcIndice *ix);
/* The name behind a tree item (from EXM_COMMAND with EX_TREE_SELECT or
 * EX_TREE_ACTIVATE), or 0 for a group. */
const ExcSimbolo *excodice_albero_voce(ExWindow albero, const ExcIndice *ix,
                                       ExTreeItem voce);

/* The library's version, "0.001". */
const char *excodice_versione(void);

#ifdef __cplusplus
}
#endif

#endif /* EXCODICE_H */
