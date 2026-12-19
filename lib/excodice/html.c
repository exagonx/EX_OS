/* =============================================================================
 * lib/excodice/html.c - the colours of HTML pages, and of PHP inside them
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! A PHP FILE IS AN HTML PAGE WITH ISLANDS OF CODE. Outside <?php ... ?>
 * it is HTML, inside it is PHP: one driver for both, and the code's islands
 * go to the code lexer with PHP's table. <script> is the same with
 * JavaScript's, <style> gets the little CSS needs: comments, properties,
 * strings.
 *
 * The state a line ends in, one byte:
 *   bits 0-2  the code lexer's state (S_*) inside PHP, <script> or <style>
 *   bits 3-5  where the HTML is: text, a tag, a comment, script, style...
 *   bit  6    inside <?php ... ?>
 * ============================================================================= */
#include "interno.h"

#define H_TESTO        0
#define H_TAG          1
#define H_COMMENTO     2
#define H_SCRIPT       3
#define H_STYLE        4
#define H_TAG_SCRIPT   5    /* inside <script ...>: after '>' comes JavaScript */
#define H_TAG_STYLE    6
#define H_VALORE       7    /* an attribute's "..." going on to the next line */

#define H_INTERNO(s)   ((s) & 7u)
#define H_DOVE(s)      (((s) >> 3) & 7u)
#define H_PHP(s)       (((s) >> 6) & 1u)
#define H_FAI(in, dove, php) (((in) & 7u) | (((dove) & 7u) << 3) | ((php) ? 0x40u : 0u))

const char *const html_tag[] = {
    "a", "abbr", "address", "area", "article", "aside", "audio", "b", "base",
    "blockquote", "body", "br", "button", "canvas", "caption", "cite", "code",
    "col", "colgroup", "data", "datalist", "dd", "del", "details", "dfn",
    "dialog", "div", "dl", "dt", "em", "embed", "fieldset", "figcaption",
    "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "head",
    "header", "hr", "html", "i", "iframe", "img", "input", "ins", "kbd",
    "label", "legend", "li", "link", "main", "map", "mark", "menu", "meta",
    "meter", "nav", "noscript", "object", "ol", "optgroup", "option",
    "output", "p", "picture", "pre", "progress", "q", "s", "samp", "script",
    "section", "select", "small", "source", "span", "strong", "style", "sub",
    "summary", "sup", "svg", "table", "tbody", "td", "template", "textarea",
    "tfoot", "th", "thead", "time", "title", "tr", "track", "u", "ul", "var",
    "video", "wbr", 0
};

const char *const html_attributi[] = {
    "accept", "action", "alt", "async", "autocomplete", "autofocus",
    "charset", "checked", "class", "cols", "colspan", "content",
    "contenteditable", "controls", "data-", "defer", "dir", "disabled",
    "download", "draggable", "enctype", "for", "form", "height", "hidden",
    "href", "hreflang", "http-equiv", "id", "lang", "list", "loop", "max",
    "maxlength", "media", "method", "min", "multiple", "muted", "name",
    "novalidate", "onblur", "onchange", "onclick", "onfocus", "oninput",
    "onkeydown", "onkeyup", "onload", "onmouseover", "onsubmit", "pattern",
    "placeholder", "poster", "readonly", "rel", "required", "rows",
    "rowspan", "selected", "size", "span", "src", "srcset", "start", "step",
    "style", "tabindex", "target", "title", "type", "value", "width", 0
};

/* Where `cosa` starts at or after i, case ignored; `fine` if nowhere. */
static unsigned int trova(const char *riga, unsigned int i, unsigned int fine,
                          const char *cosa)
{
    unsigned int n = (unsigned int)strlen(cosa);

    for (; i + n <= fine; i++)
        if (strncasecmp(riga + i, cosa, n) == 0) return i;
    return fine;
}

static void tingi(unsigned char *ruoli, unsigned int da, unsigned int a, unsigned int r)
{
    while (da < a) ruoli[da++] = (unsigned char)r;
}

/* The start of PHP inside HTML: "<?php", "<?=" or the short "<?". */
static unsigned int apre_php(const char *riga, unsigned int i, unsigned int fine)
{
    if (i + 1 >= fine || riga[i] != '<' || riga[i + 1] != '?') return 0;
    if (i + 5 <= fine && strncasecmp(riga + i + 2, "php", 3) == 0) return 5;
    if (i + 2 < fine && riga[i + 2] == '=') return 3;
    if (i + 4 <= fine && strncasecmp(riga + i + 2, "xml", 3) == 0) return 0;
    return 2;
}

/* CSS: comments, "prop: valore;", strings, numbers with their units. */
static unsigned int colora_css(const char *riga, unsigned int da, unsigned int fine,
                               unsigned char *ruoli, unsigned int interno)
{
    unsigned int i = da;
    int dentro_graffe = 0;      /* we do not know across lines: a property is "name:" */

    while (i < fine) {
        if (interno == S_BLOCCO) {
            unsigned int f = trova(riga, i, fine, "*/");

            if (f < fine) { tingi(ruoli, i, f + 2, EX_CODE_COMMENT); i = f + 2; interno = S_NORMALE; }
            else          { tingi(ruoli, i, fine, EX_CODE_COMMENT); i = fine; }
            continue;
        }
        if (riga[i] == '/' && i + 1 < fine && riga[i + 1] == '*') { interno = S_BLOCCO; continue; }
        if (riga[i] == '"' || riga[i] == '\'') {
            char q = riga[i];
            unsigned int k = i + 1;

            while (k < fine && riga[k] != q) k++;
            if (k < fine) k++;
            tingi(ruoli, i, k, EX_CODE_STRING);
            i = k;
            continue;
        }
        if (lettera((unsigned char)riga[i]) || riga[i] == '-') {
            unsigned int k = i, j;

            while (k < fine && (lettera((unsigned char)riga[k]) || cifra((unsigned char)riga[k]) ||
                                riga[k] == '-')) k++;
            j = k;
            while (j < fine && riga[j] == ' ') j++;
            tingi(ruoli, i, k, (j < fine && riga[j] == ':' && (dentro_graffe || j + 1 >= fine ||
                                riga[j + 1] == ' ' || riga[j + 1] != ':'))
                                   ? EX_CODE_ATTRIBUTE : EX_CODE_NORMAL);
            i = k;
            continue;
        }
        if (cifra((unsigned char)riga[i]) || riga[i] == '#') {
            unsigned int k = i + 1;

            while (k < fine && (cifra((unsigned char)riga[k]) || lettera((unsigned char)riga[k]) ||
                                riga[k] == '.' || riga[k] == '%')) k++;
            tingi(ruoli, i, k, EX_CODE_NUMBER);
            i = k;
            continue;
        }
        if (riga[i] == '{') dentro_graffe = 1;
        if (riga[i] == '}') dentro_graffe = 0;
        if (riga[i] != ' ' && riga[i] != '\t')
            ruoli[i] = strchr("{}:;,()", riga[i]) ? EX_CODE_SYMBOL : EX_CODE_OPERATOR;
        i++;
    }
    return interno;
}

unsigned int colora_html(const ExcColora *c, const char *riga, unsigned char *ruoli,
                         unsigned int stato, int php, unsigned char *zona)
{
    const Lingua *Lphp = lingua_di(EXC_PHP), *Ljs = lingua_js();
    unsigned int n = (unsigned int)strlen(riga);
    unsigned int i = 0;
    unsigned int interno = H_INTERNO(stato), dove = H_DOVE(stato);
    int in_php = php && H_PHP(stato);

    while (i < n) {
        if (in_php) {
            /* up to "?>" - but not one inside a string or a comment */
            unsigned int f = i, st = interno;
            Pezzo p;

            while (f < n) {
                unsigned int prima = f;

                if (S_TIPO(st) == S_NORMALE && f + 1 < n && riga[f] == '?' && riga[f + 1] == '>') break;
                pezzo_dopo(Lphp, riga, n, &f, &st, &p);
                if (p.tipo == P_COMMENTO && S_TIPO(st) == S_NORMALE) {
                    /* a line comment ends at ?> too */
                    unsigned int k = trova(riga, prima, f, "?>");

                    if (k < f) { f = k; break; }
                }
            }
            interno = colora_codice(Lphp, c->ix, riga, i, f, ruoli, interno) & 7u;
            if (zona) tingi(zona, i, f, Z_PHP);
            i = f;
            if (i + 1 < n && riga[i] == '?' && riga[i + 1] == '>') {
                tingi(ruoli, i, i + 2, EX_CODE_PREPROC);
                i += 2;
                in_php = 0;
                interno = S_NORMALE;
            }
            continue;
        }

        if (php) {
            unsigned int k = apre_php(riga, i, n);

            if (k) {
                tingi(ruoli, i, i + k, EX_CODE_PREPROC);
                i += k;
                in_php = 1;
                interno = S_NORMALE;
                continue;
            }
        }

        switch (dove) {
        case H_TESTO: {
            if (riga[i] == '&') {
                unsigned int k = i + 1;

                while (k < n && k - i < 12 && (lettera((unsigned char)riga[k]) ||
                                              cifra((unsigned char)riga[k]) || riga[k] == '#')) k++;
                if (k < n && riga[k] == ';') { tingi(ruoli, i, k + 1, EX_CODE_CONSTANT); i = k + 1; continue; }
                i++;
                continue;
            }
            if (riga[i] != '<') { i++; continue; }
            if (i + 3 < n && strncmp(riga + i, "<!--", 4) == 0) {
                dove = H_COMMENTO;
                tingi(ruoli, i, i + 4, EX_CODE_COMMENT);
                i += 4;
                continue;
            }
            if (i + 1 < n && (lettera((unsigned char)riga[i + 1]) || riga[i + 1] == '/' ||
                              riga[i + 1] == '!')) {
                unsigned int k = i + 1, nome;
                int chiude = (riga[k] == '/');

                if (chiude || riga[k] == '!') k++;
                nome = k;
                while (k < n && (lettera((unsigned char)riga[k]) || cifra((unsigned char)riga[k]) ||
                                 riga[k] == '-' || riga[k] == ':')) k++;
                tingi(ruoli, i, k, EX_CODE_TAG);
                dove = H_TAG;
                if (!chiude && k - nome == 6 && strncasecmp(riga + nome, "script", 6) == 0) dove = H_TAG_SCRIPT;
                if (!chiude && k - nome == 5 && strncasecmp(riga + nome, "style", 5) == 0)  dove = H_TAG_STYLE;
                i = k;
                continue;
            }
            i++;
            continue;
        }

        case H_COMMENTO: {
            unsigned int f = trova(riga, i, n, "-->");

            if (f < n) { tingi(ruoli, i, f + 3, EX_CODE_COMMENT); i = f + 3; dove = H_TESTO; }
            else       { tingi(ruoli, i, n, EX_CODE_COMMENT); i = n; }
            continue;
        }

        case H_VALORE: {
            unsigned int f = i;

            while (f < n && riga[f] != '"' && !(php && apre_php(riga, f, n))) f++;
            tingi(ruoli, i, f < n && riga[f] == '"' ? f + 1 : f, EX_CODE_STRING);
            if (f < n && riga[f] == '"') { i = f + 1; dove = H_TAG; }
            else i = f;
            continue;
        }

        case H_TAG: case H_TAG_SCRIPT: case H_TAG_STYLE: {
            unsigned char ch = (unsigned char)riga[i];

            if (ch == '>' || (ch == '/' && i + 1 < n && riga[i + 1] == '>')) {
                unsigned int k = (ch == '>') ? i + 1 : i + 2;

                tingi(ruoli, i, k, EX_CODE_TAG);
                i = k;
                dove = (dove == H_TAG_SCRIPT && ch == '>') ? H_SCRIPT
                     : (dove == H_TAG_STYLE && ch == '>')  ? H_STYLE : H_TESTO;
                interno = S_NORMALE;
                continue;
            }
            if (ch == '"' || ch == '\'') {
                unsigned int k = i + 1;

                while (k < n && riga[k] != (char)ch && !(php && apre_php(riga, k, n))) k++;
                if (k < n && riga[k] == (char)ch) { tingi(ruoli, i, k + 1, EX_CODE_STRING); i = k + 1; }
                else {
                    tingi(ruoli, i, k, EX_CODE_STRING);
                    i = k;
                    if (k >= n && ch == '"' && dove == H_TAG) dove = H_VALORE;
                }
                continue;
            }
            if (lettera(ch)) {
                unsigned int k = i;

                while (k < n && (lettera((unsigned char)riga[k]) || cifra((unsigned char)riga[k]) ||
                                 riga[k] == '-' || riga[k] == ':')) k++;
                tingi(ruoli, i, k, EX_CODE_ATTRIBUTE);
                i = k;
                continue;
            }
            if (ch == '=') ruoli[i] = EX_CODE_OPERATOR;
            i++;
            continue;
        }

        case H_SCRIPT: case H_STYLE: {
            unsigned int f = trova(riga, i, n, dove == H_SCRIPT ? "</script" : "</style");

            if (php) {
                unsigned int k;

                for (k = i; k < f; k++) if (apre_php(riga, k, n)) { f = k; break; }
            }
            if (dove == H_SCRIPT) interno = colora_codice(Ljs, c->ix, riga, i, f, ruoli, interno) & 7u;
            else                  interno = colora_css(riga, i, f, ruoli, interno) & 7u;
            if (zona) tingi(zona, i, f, dove == H_SCRIPT ? Z_SCRIPT : Z_STYLE);
            i = f;
            if (i < n && riga[i] == '<' && !(php && apre_php(riga, i, n))) {
                dove = H_TESTO;
                interno = S_NORMALE;
            }
            continue;
        }

        default:
            dove = H_TESTO;
            break;
        }
    }
    return H_FAI(interno, dove, in_php);
}
