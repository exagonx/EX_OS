/* =============================================================================
 * lib/excodice/lingue.c - the languages, the lexer, the colours of code
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! A LANGUAGE IS A TABLE, NOT A FUNCTION. C, C++, Java, Rust, PHP and
 * FreeBASIC differ in their words, their comments and their strings, not in
 * how a line is cut: one lexer reads a descriptor. HTML is the only one with
 * a shape of its own (tags), and it has its own function in html.c.
 * ============================================================================= */
#include "interno.h"

/* ---------------------------------------------------------------- C ------- */
static const char *const c_chiavi[] = {
    "auto", "break", "case", "const", "continue", "default", "do", "else",
    "enum", "extern", "for", "goto", "if", "inline", "register", "restrict",
    "return", "sizeof", "static", "struct", "switch", "typedef", "union",
    "volatile", "while", "_Alignas", "_Alignof", "_Atomic", "_Generic",
    "_Noreturn", "_Static_assert", "_Thread_local", "alignas", "alignof",
    "static_assert", "thread_local", "typeof", "constexpr", "__attribute__",
    "asm", "__asm__", 0
};
static const char *const c_tipi[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed",
    "unsigned", "_Bool", "bool", "_Complex", "size_t", "ssize_t", "ptrdiff_t",
    "intptr_t", "uintptr_t", "int8_t", "int16_t", "int32_t", "int64_t",
    "uint8_t", "uint16_t", "uint32_t", "uint64_t", "off_t", "pid_t", "time_t",
    "wchar_t", "va_list", "FILE", "DIR", 0
};
static const char *const c_costanti[] = {
    "NULL", "true", "false", "nullptr", "EOF", "stdin", "stdout", "stderr",
    "errno", "__FILE__", "__LINE__", "__func__", 0
};

/* -------------------------------------------------------------- C++ ------- */
static const char *const cpp_chiavi[] = {
    "auto", "break", "case", "const", "continue", "default", "do", "else",
    "enum", "extern", "for", "goto", "if", "inline", "register", "return",
    "sizeof", "static", "struct", "switch", "typedef", "union", "volatile",
    "while", "alignas", "alignof", "and", "asm", "bitand", "bitor", "catch",
    "class", "compl", "concept", "consteval", "constexpr", "constinit",
    "const_cast", "co_await", "co_return", "co_yield", "decltype", "delete",
    "dynamic_cast", "explicit", "export", "friend", "mutable", "namespace",
    "new", "noexcept", "not", "operator", "or", "private", "protected",
    "public", "reinterpret_cast", "requires", "static_assert", "static_cast",
    "template", "throw", "try", "typeid", "typename", "using", "virtual",
    "xor", "override", "final", 0
};
static const char *const cpp_tipi[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed",
    "unsigned", "bool", "wchar_t", "char8_t", "char16_t", "char32_t",
    "size_t", "ssize_t", "ptrdiff_t", "intptr_t", "uintptr_t", "int8_t",
    "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t",
    "uint64_t", "string", "vector", "map", "set", "list", "array",
    "unique_ptr", "shared_ptr", "FILE", "std", 0
};
static const char *const cpp_costanti[] = {
    "NULL", "true", "false", "nullptr", "this", "EOF", "__FILE__", "__LINE__",
    "__func__", 0
};

/* ------------------------------------------------------------- Java ------- */
static const char *const java_chiavi[] = {
    "abstract", "assert", "break", "case", "catch", "class", "continue",
    "default", "do", "else", "enum", "extends", "final", "finally", "for",
    "goto", "if", "implements", "import", "instanceof", "interface", "native",
    "new", "package", "private", "protected", "public", "return", "static",
    "strictfp", "super", "switch", "synchronized", "throw", "throws",
    "transient", "try", "volatile", "while", "var", "record", "yield",
    "sealed", "permits", "module", "requires", "exports", "const", 0
};
static const char *const java_tipi[] = {
    "boolean", "byte", "char", "short", "int", "long", "float", "double",
    "void", "String", "Object", "Integer", "Long", "Double", "Float",
    "Boolean", "Character", "Byte", "Short", "List", "ArrayList", "Map",
    "HashMap", "Set", "HashSet", "StringBuilder", "Exception", 0
};
static const char *const java_costanti[] = { "true", "false", "null", "this", 0 };

/* ------------------------------------------------------------- Rust ------- */
static const char *const rust_chiavi[] = {
    "as", "async", "await", "break", "const", "continue", "crate", "dyn",
    "else", "enum", "extern", "fn", "for", "if", "impl", "in", "let", "loop",
    "match", "mod", "move", "mut", "pub", "ref", "return", "static", "struct",
    "super", "trait", "type", "unsafe", "use", "where", "while", "union",
    "macro_rules", 0
};
static const char *const rust_tipi[] = {
    "i8", "i16", "i32", "i64", "i128", "isize", "u8", "u16", "u32", "u64",
    "u128", "usize", "f32", "f64", "bool", "char", "str", "String", "Vec",
    "Option", "Result", "Box", "Rc", "Arc", "RefCell", "Cell", "HashMap",
    "HashSet", "BTreeMap", "Self", 0
};
static const char *const rust_costanti[] = {
    "true", "false", "None", "Some", "Ok", "Err", "self", 0
};
static const char *const rust_funzioni[] = {
    "println!(fmt, args...)", "print!(fmt, args...)", "eprintln!(fmt, args...)",
    "format!(fmt, args...)", "vec![elementi...]", "panic!(fmt, args...)",
    "assert!(condizione, fmt...)", "assert_eq!(sinistra, destra, fmt...)",
    "assert_ne!(sinistra, destra, fmt...)", "write!(dest, fmt, args...)",
    "writeln!(dest, fmt, args...)", "todo!()", "unreachable!()",
    "matches!(espressione, schema)", 0
};

/* -------------------------------------------------------------- PHP ------- */
static const char *const php_chiavi[] = {
    "abstract", "and", "array", "as", "break", "callable", "case", "catch",
    "class", "clone", "const", "continue", "declare", "default", "do", "echo",
    "else", "elseif", "empty", "enddeclare", "endfor", "endforeach", "endif",
    "endswitch", "endwhile", "enum", "extends", "final", "finally", "fn",
    "for", "foreach", "function", "global", "goto", "if", "implements",
    "include", "include_once", "instanceof", "insteadof", "interface",
    "isset", "list", "match", "namespace", "new", "or", "print", "private",
    "protected", "public", "readonly", "require", "require_once", "return",
    "static", "switch", "throw", "trait", "try", "unset", "use", "var",
    "while", "xor", "yield", "die", "exit", 0
};
static const char *const php_tipi[] = {
    "int", "float", "string", "bool", "object", "mixed", "void", "iterable",
    "never", "self", "parent", 0
};
static const char *const php_costanti[] = {
    "true", "false", "null", "PHP_EOL", "PHP_INT_MAX", "PHP_VERSION",
    "__FILE__", "__LINE__", "__DIR__", "__CLASS__", "__FUNCTION__",
    "__METHOD__", "__NAMESPACE__", "E_ALL", "ENT_QUOTES", 0
};
static const char *const php_funzioni[] = {
    "strlen(string $string): int",
    "str_replace(array|string $search, array|string $replace, string|array $subject, int &$count = null): string|array",
    "substr(string $string, int $offset, ?int $length = null): string",
    "strpos(string $haystack, string $needle, int $offset = 0): int|false",
    "str_contains(string $haystack, string $needle): bool",
    "str_starts_with(string $haystack, string $needle): bool",
    "str_ends_with(string $haystack, string $needle): bool",
    "explode(string $separator, string $string, int $limit = PHP_INT_MAX): array",
    "implode(string $separator, array $array): string",
    "trim(string $string, string $characters = \" \\n\\r\\t\\v\\0\"): string",
    "strtolower(string $string): string",
    "strtoupper(string $string): string",
    "ucfirst(string $string): string",
    "sprintf(string $format, mixed ...$values): string",
    "printf(string $format, mixed ...$values): int",
    "number_format(float $num, int $decimals = 0, ?string $decimal_separator = \".\", ?string $thousands_separator = \",\"): string",
    "htmlspecialchars(string $string, int $flags = ENT_QUOTES, ?string $encoding = null, bool $double_encode = true): string",
    "nl2br(string $string, bool $use_xhtml = true): string",
    "count(Countable|array $value, int $mode = COUNT_NORMAL): int",
    "array_push(array &$array, mixed ...$values): int",
    "array_pop(array &$array): mixed",
    "array_shift(array &$array): mixed",
    "array_keys(array $array): array",
    "array_values(array $array): array",
    "array_merge(array ...$arrays): array",
    "array_map(?callable $callback, array $array, array ...$arrays): array",
    "array_filter(array $array, ?callable $callback = null, int $mode = 0): array",
    "array_key_exists(string|int $key, array $array): bool",
    "in_array(mixed $needle, array $haystack, bool $strict = false): bool",
    "sort(array &$array, int $flags = SORT_REGULAR): true",
    "isset(mixed $var, mixed ...$vars): bool",
    "unset(mixed $var, mixed ...$vars): void",
    "empty(mixed $var): bool",
    "is_array(mixed $value): bool",
    "is_numeric(mixed $value): bool",
    "intval(mixed $value, int $base = 10): int",
    "var_dump(mixed $value, mixed ...$values): void",
    "print_r(mixed $value, bool $return = false): string|true",
    "json_encode(mixed $value, int $flags = 0, int $depth = 512): string|false",
    "json_decode(string $json, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed",
    "date(string $format, ?int $timestamp = null): string",
    "time(): int",
    "file_get_contents(string $filename, bool $use_include_path = false, $context = null, int $offset = 0, ?int $length = null): string|false",
    "file_put_contents(string $filename, mixed $data, int $flags = 0, $context = null): int|false",
    "fopen(string $filename, string $mode, bool $use_include_path = false, $context = null)",
    "fwrite($stream, string $data, ?int $length = null): int|false",
    "fgets($stream, ?int $length = null): string|false",
    "fclose($stream): bool",
    "header(string $header, bool $replace = true, int $response_code = 0): void",
    "session_start(array $options = []): bool",
    "preg_match(string $pattern, string $subject, array &$matches = null, int $flags = 0, int $offset = 0): int|false",
    "preg_replace(string|array $pattern, string|array $replacement, string|array $subject, int $limit = -1, int &$count = null): string|array|null",
    "round(int|float $num, int $precision = 0): float",
    "floor(int|float $num): float",
    "ceil(int|float $num): float",
    "max(mixed $value, mixed ...$values): mixed",
    "min(mixed $value, mixed ...$values): mixed",
    "rand(int $min, int $max): int",
    "md5(string $string, bool $binary = false): string",
    "password_hash(string $password, string|int|null $algo, array $options = []): string",
    "password_verify(string $password, string $hash): bool",
    "urlencode(string $string): string",
    "define(string $constant_name, mixed $value): bool",
    0
};

/* -------------------------------------------------------- FreeBASIC ------- */
static const char *const fb_chiavi[] = {
    "abstract", "alias", "and", "andalso", "as", "base", "byref", "byval",
    "call", "case", "cast", "cdecl", "class", "common", "const",
    "constructor", "continue", "data", "declare", "defint", "delete",
    "destructor", "dim", "do", "else", "elseif", "end", "endif", "enum",
    "exit", "explicit", "export", "extends", "extern", "for", "function",
    "gosub", "goto", "if", "iif", "implements", "import", "is", "let", "lib",
    "loop", "mod", "namespace", "naked", "new", "next", "not", "operator",
    "option", "or", "orelse", "overload", "override", "pascal", "preserve",
    "private", "property", "protected", "public", "redim", "restore",
    "resume", "return", "scope", "select", "shared", "shl", "shr", "static",
    "stdcall", "step", "sub", "then", "this", "to", "type", "union", "until",
    "using", "var", "virtual", "wend", "while", "with", "xor", 0
};
static const char *const fb_tipi[] = {
    "any", "boolean", "byte", "ubyte", "short", "ushort", "integer",
    "uinteger", "long", "ulong", "longint", "ulongint", "single", "double",
    "string", "zstring", "wstring", "ptr", "pointer", 0
};
static const char *const fb_costanti[] = { "true", "false", "null", 0 };
static const char *const fb_funzioni[] = {
    "Print(espressioni...)", "Input(prompt, variabili...)",
    "Locate(riga As Integer, colonna As Integer, stato As Integer)",
    "Color(primo_piano As ULong, sfondo As ULong)", "Cls(modo As Integer)",
    "Sleep(ms As Long, modo As Long)", "Len(s As String) As Integer",
    "Mid(s As String, inizio As Integer, n As Integer) As String",
    "Left(s As String, n As Integer) As String",
    "Right(s As String, n As Integer) As String",
    "Chr(codice As Integer) As String", "Asc(s As String, posizione As Integer) As ULong",
    "Str(numero) As String", "Val(s As String) As Double",
    "Int(numero As Double) As Double", "Abs(numero)", "Sqr(numero As Double) As Double",
    "Rnd(seme As Single) As Double", "Randomize(seme As Double, generatore As Integer)",
    "Timer() As Double", "Date() As String", "Time() As String",
    "InStr(inizio As Integer, s As String, cerca As String) As Integer",
    "UCase(s As String) As String", "LCase(s As String) As String",
    "Trim(s As String) As String", "LTrim(s As String) As String",
    "RTrim(s As String) As String", "Space(n As Integer) As String",
    "String(n As Integer, carattere) As String", "Inkey() As String",
    "GetKey() As Long", "Allocate(byte As UInteger) As Any Ptr",
    "CAllocate(n As UInteger, misura As UInteger) As Any Ptr",
    "Reallocate(p As Any Ptr, byte As UInteger) As Any Ptr",
    "Deallocate(p As Any Ptr)", "Screen(modo As Integer, profondita As Integer, pagine As Integer, flag As Integer)",
    "ScreenRes(larghezza As Integer, altezza As Integer, profondita As Integer, pagine As Integer, flag As Integer)",
    "PSet(x, y, colore)", "Shell(comando As String) As Long",
    "Command(indice As Integer) As String", "Environ(nome As String) As String",
    "FreeFile() As Long", "Eof(numero As Long) As Long",
    "Kill(nome As String) As Long", "MkDir(cartella As String) As Long",
    "Dir(schema As String, attributi As Integer) As String", 0
};

/* ------------------------------------------------------- JavaScript ------- */
static const char *const js_chiavi[] = {
    "break", "case", "catch", "class", "const", "continue", "debugger",
    "default", "delete", "do", "else", "export", "extends", "finally", "for",
    "function", "if", "import", "in", "instanceof", "let", "new", "return",
    "super", "switch", "throw", "try", "typeof", "var", "void", "while",
    "with", "yield", "async", "await", "of", "static", "get", "set", 0
};
static const char *const js_costanti[] = {
    "true", "false", "null", "undefined", "NaN", "Infinity", "this",
    "document", "window", "console", 0
};
static const char *const vuoto[] = { 0 };

static const Lingua g_lingue[EXC_LINGUE] = {
    { EXC_TESTO, "Testo", vuoto, vuoto, vuoto, vuoto,
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { EXC_C, "C", c_chiavi, c_tipi, c_costanti, vuoto,
      0, "//", 0, "/*", "*/", 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0 },
    { EXC_CPP, "C++", cpp_chiavi, cpp_tipi, cpp_costanti, vuoto,
      0, "//", 0, "/*", "*/", 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0 },
    { EXC_FREEBASIC, "FreeBASIC", fb_chiavi, fb_tipi, fb_costanti, fb_funzioni,
      1, 0, 0, "/'", "'/", 0, 0, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0, 0, 0 },
    { EXC_JAVA, "Java", java_chiavi, java_tipi, java_costanti, vuoto,
      0, "//", 0, "/*", "*/", 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1 },
    { EXC_RUST, "Rust", rust_chiavi, rust_tipi, rust_costanti, rust_funzioni,
      0, "//", 0, "/*", "*/", 1, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0 },
    { EXC_PHP, "PHP", php_chiavi, php_tipi, php_costanti, php_funzioni,
      0, "//", "#", "/*", "*/", 0, 1, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0 },
    { EXC_HTML, "HTML", vuoto, vuoto, vuoto, vuoto,
      1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
};

static const Lingua g_js = {
    EXC_HTML, "JavaScript", js_chiavi, vuoto, js_costanti, vuoto,
    0, "//", 0, "/*", "*/", 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0
};

const Lingua *lingua_di(int id)
{
    if (id < 0 || id >= EXC_LINGUE) id = EXC_TESTO;
    return &g_lingue[id];
}

const Lingua *lingua_js(void) { return &g_js; }

const char *excodice_lingua_nome(int lingua) { return lingua_di(lingua)->nome; }

/* ! THE EXTENSION DECIDES, as the user asked: "attivabile in automatico
 * quando apre o salva il file con l'estensione". A .h is C: a C++ header
 * written as .h reads well as C (the colours of class and template are the
 * only loss), the other way round C code would get C++'s words. */
int excodice_lingua(const char *nome)
{
    static const struct { const char *est; int l; } T[] = {
        { "c", EXC_C }, { "h", EXC_C }, { "i", EXC_C },
        { "cpp", EXC_CPP }, { "cc", EXC_CPP }, { "cxx", EXC_CPP },
        { "c++", EXC_CPP }, { "hpp", EXC_CPP }, { "hh", EXC_CPP },
        { "hxx", EXC_CPP }, { "h++", EXC_CPP }, { "ipp", EXC_CPP },
        { "bas", EXC_FREEBASIC }, { "bi", EXC_FREEBASIC },
        { "java", EXC_JAVA }, { "rs", EXC_RUST },
        { "php", EXC_PHP }, { "phtml", EXC_PHP }, { "php3", EXC_PHP },
        { "php4", EXC_PHP }, { "php5", EXC_PHP }, { "php7", EXC_PHP },
        { "php8", EXC_PHP }, { "inc", EXC_PHP },
        { "htm", EXC_HTML }, { "html", EXC_HTML }, { "xhtml", EXC_HTML },
        { "shtml", EXC_HTML },
    };
    const char *p, *punto = 0, *barra = 0;
    unsigned int i;

    if (!nome) return EXC_TESTO;
    for (p = nome; *p; p++) {
        if (*p == '/') barra = p;
        if (*p == '.') punto = p;
    }
    if (!punto || (barra && punto < barra) || punto[1] == '\0') return EXC_TESTO;
    for (i = 0; i < sizeof(T) / sizeof(T[0]); i++)
        if (strcasecmp(punto + 1, T[i].est) == 0) return T[i].l;
    return EXC_TESTO;
}

int lettera(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

int cifra(unsigned char c) { return c >= '0' && c <= '9'; }

static int minuscola(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int nella(const char *const *tab, const char *p, unsigned int n, int senza)
{
    int i;

    for (i = 0; tab[i]; i++) {
        unsigned int k;

        if (strlen(tab[i]) != n) continue;
        if (!senza) { if (strncmp(tab[i], p, n) == 0) return 1; continue; }
        for (k = 0; k < n; k++)
            if (minuscola((unsigned char)tab[i][k]) != minuscola((unsigned char)p[k])) break;
        if (k == n) return 1;
    }
    return 0;
}

int stesso_nome(const Lingua *L, const char *a, const char *b, unsigned int n)
{
    unsigned int k;

    if (!L->senza_maiuscole) return strncmp(a, b, n) == 0;
    for (k = 0; k < n; k++)
        if (minuscola((unsigned char)a[k]) != minuscola((unsigned char)b[k])) return 0;
    return 1;
}

static int comincia(const char *riga, unsigned int i, unsigned int fine, const char *s)
{
    unsigned int k;

    if (!s) return 0;
    for (k = 0; s[k]; k++)
        if (i + k >= fine || riga[i + k] != s[k]) return 0;
    return 1;
}

static int e_operatore(char c)
{
    return c && strchr("+-*/%=<>!&|^~?:", c) != 0;
}

/* The end of a "..." string from i (after the quote); returns where it
 * stopped, *chiusa = 1 if the quote was found. */
static unsigned int fine_stringa(const Lingua *L, const char *riga, unsigned int i,
                                 unsigned int fine, char q, int *chiusa)
{
    *chiusa = 0;
    while (i < fine) {
        if (L->barra_inversa && riga[i] == '\\' && i + 1 < fine) { i += 2; continue; }
        if (riga[i] == q) {
            if (L->virgolette_doppie && q == '"' && i + 1 < fine && riga[i + 1] == '"') {
                i += 2;
                continue;
            }
            *chiusa = 1;
            return i + 1;
        }
        i++;
    }
    return i;
}

/* A block comment from i (inside it already, depth `prof`). */
static unsigned int fine_blocco(const Lingua *L, const char *riga, unsigned int i,
                                unsigned int fine, unsigned int *prof)
{
    unsigned int la = (unsigned int)strlen(L->blocco_apri);
    unsigned int lc = (unsigned int)strlen(L->blocco_chiudi);

    while (i < fine) {
        if (L->blocco_annida && comincia(riga, i, fine, L->blocco_apri)) {
            if (*prof < 15) (*prof)++;
            i += la;
            continue;
        }
        if (comincia(riga, i, fine, L->blocco_chiudi)) {
            i += lc;
            if (*prof > 0) (*prof)--;
            if (*prof == 0) return i;
            continue;
        }
        i++;
    }
    return i;
}

/* A Rust raw string r#"..."#: ends at a quote followed by `cancelletti` #'s. */
static unsigned int fine_grezza(const char *riga, unsigned int i, unsigned int fine,
                                unsigned int cancelletti, int *chiusa)
{
    *chiusa = 0;
    while (i < fine) {
        if (riga[i] == '"') {
            unsigned int k = 0;

            while (k < cancelletti && i + 1 + k < fine && riga[i + 1 + k] == '#') k++;
            if (k == cancelletti) { *chiusa = 1; return i + 1 + k; }
        }
        i++;
    }
    return i;
}

void pezzo_dopo(const Lingua *L, const char *riga, unsigned int fine,
                unsigned int *pi, unsigned int *stato, Pezzo *p)
{
    unsigned int i = *pi, st = *stato;
    unsigned char c;
    int chiusa;

    p->da = i;
    if (i >= fine) { p->tipo = P_FINE; p->a = i; return; }

    /* What a line before left open goes on first. */
    switch (S_TIPO(st)) {
    case S_BLOCCO: {
        unsigned int prof = S_CONTO(st) ? S_CONTO(st) : 1;

        i = fine_blocco(L, riga, i, fine, &prof);
        st = prof ? S_FAI(S_BLOCCO, prof) : S_NORMALE;
        p->tipo = P_COMMENTO;
        goto fatto;
    }
    case S_STRINGA:
        i = fine_stringa(L, riga, i, fine, '"', &chiusa);
        st = chiusa ? S_NORMALE : st;
        p->tipo = P_STRINGA;
        goto fatto;
    case S_APICE:
        i = fine_stringa(L, riga, i, fine, '\'', &chiusa);
        st = chiusa ? S_NORMALE : st;
        p->tipo = P_STRINGA;
        goto fatto;
    case S_GREZZA:
        i = fine_grezza(riga, i, fine, S_CONTO(st), &chiusa);
        st = chiusa ? S_NORMALE : st;
        p->tipo = P_STRINGA;
        goto fatto;
    case S_TESTO3:
        while (i < fine && !comincia(riga, i, fine, "\"\"\"")) {
            if (riga[i] == '\\' && i + 1 < fine) i++;
            i++;
        }
        if (i < fine) { i += 3; st = S_NORMALE; }
        p->tipo = P_STRINGA;
        goto fatto;
    default:
        break;
    }

    c = (unsigned char)riga[i];

    if (c == ' ' || c == '\t' || c == '\r') {
        while (i < fine && (riga[i] == ' ' || riga[i] == '\t' || riga[i] == '\r')) i++;
        p->tipo = P_SPAZIO;
        goto fatto;
    }

    /* comments */
    if (L->blocco_apri && comincia(riga, i, fine, L->blocco_apri)) {
        unsigned int prof = 1;

        i = fine_blocco(L, riga, i + (unsigned int)strlen(L->blocco_apri), fine, &prof);
        st = prof ? S_FAI(S_BLOCCO, prof) : S_NORMALE;
        p->tipo = P_COMMENTO;
        goto fatto;
    }
    if (comincia(riga, i, fine, L->riga_comm1) || comincia(riga, i, fine, L->riga_comm2) ||
        (L->apice_commento && c == '\'')) {
        /* PHP's # and // end at ?> - colora_html cut `fine` there already */
        i = fine;
        p->tipo = P_COMMENTO;
        goto fatto;
    }
    if (L->rem_commento && (c == 'r' || c == 'R') && i + 3 <= fine &&
        nella((const char *const[]){ "rem", 0 }, riga + i, 3, 1) &&
        (i + 3 == fine || !lettera((unsigned char)riga[i + 3]))) {
        unsigned int k = 0;

        /* REM only as the first word of a statement */
        while (k < i && (riga[k] == ' ' || riga[k] == '\t')) k++;
        if (k == i || (i > 0 && riga[i - 1] == ':') ||
            (i > 1 && riga[i - 2] == ':' && riga[i - 1] == ' ')) {
            i = fine;
            p->tipo = P_COMMENTO;
            goto fatto;
        }
    }

    /* the preprocessor and its cousins */
    if (L->cancelletto && c == '#') {
        unsigned int k = 0;

        while (k < i && (riga[k] == ' ' || riga[k] == '\t')) k++;
        if (k == i) {
            i++;
            while (i < fine && (riga[i] == ' ' || riga[i] == '\t')) i++;
            while (i < fine && lettera((unsigned char)riga[i])) i++;
            p->tipo = P_PREPRO;
            goto fatto;
        }
    }
    if (L->attributi_rust && c == '#' && i + 1 < fine &&
        (riga[i + 1] == '[' || (riga[i + 1] == '!' && i + 2 < fine && riga[i + 2] == '['))) {
        int prof = 0;

        while (i < fine) {
            if (riga[i] == '[') prof++;
            if (riga[i] == ']' && --prof == 0) { i++; break; }
            i++;
        }
        p->tipo = P_PREPRO;
        goto fatto;
    }
    if (L->chiocciola && c == '@' && i + 1 < fine && lettera((unsigned char)riga[i + 1])) {
        i++;
        while (i < fine && (lettera((unsigned char)riga[i]) || cifra((unsigned char)riga[i]) ||
                            riga[i] == '.')) i++;
        p->tipo = P_PREPRO;
        goto fatto;
    }

    /* strings */
    if (L->testo_triplo && comincia(riga, i, fine, "\"\"\"")) {
        i += 3;
        st = S_TESTO3;
        while (i < fine && !comincia(riga, i, fine, "\"\"\"")) i++;
        if (i < fine) { i += 3; st = S_NORMALE; }
        p->tipo = P_STRINGA;
        goto fatto;
    }
    if (L->attributi_rust && (c == 'r' || c == 'b') && i + 1 < fine) {
        unsigned int k = i + (c == 'b' && riga[i + 1] == 'r' ? 2 : 1);
        unsigned int h = 0;

        if (c == 'r' || k == i + 2) {
            while (k < fine && riga[k] == '#') { k++; h++; }
            if (k < fine && riga[k] == '"' && (h > 0 || k == i + 1 || k == i + 2)) {
                i = fine_grezza(riga, k + 1, fine, h, &chiusa);
                st = chiusa ? S_NORMALE : S_FAI(S_GREZZA, h);
                p->tipo = P_STRINGA;
                goto fatto;
            }
        }
    }
    if (c == '"' || (L->apice_stringa && c == '\'')) {
        i = fine_stringa(L, riga, i + 1, fine, (char)c, &chiusa);
        if (!chiusa && L->stringhe_su_righe) st = (c == '"') ? S_STRINGA : S_APICE;
        p->tipo = P_STRINGA;
        goto fatto;
    }
    if (L->apice_carattere && c == '\'') {
        /* 'a', '\n', '\x41' - or Rust's lifetime 'a with no closing quote */
        unsigned int k = i + 1;

        if (k < fine && riga[k] == '\\') k += 2;
        else if (k < fine) {
            k++;
            while (k < fine && ((unsigned char)riga[k] & 0xC0) == 0x80) k++;  /* one UTF-8 letter */
        }
        if (k < fine && riga[k] == '\'') { i = k + 1; p->tipo = P_STRINGA; goto fatto; }
        if (L->attributi_rust && i + 1 < fine && lettera((unsigned char)riga[i + 1])) {
            i++;
            while (i < fine && (lettera((unsigned char)riga[i]) || cifra((unsigned char)riga[i]))) i++;
            p->tipo = P_VITA;
            goto fatto;
        }
        /* an unclosed '\x..': up to the next quote on the line */
        i = fine_stringa(L, riga, i + 1, fine, '\'', &chiusa);
        p->tipo = P_STRINGA;
        goto fatto;
    }

    /* numbers: 12, 0x1F, 1.5e-3, 1_000u32, &HFF */
    if (cifra(c) || (c == '.' && i + 1 < fine && cifra((unsigned char)riga[i + 1])) ||
        (L->id == EXC_FREEBASIC && c == '&' && i + 1 < fine &&
         strchr("hHoObB", riga[i + 1]) && i + 2 < fine &&
         (cifra((unsigned char)riga[i + 2]) || strchr("abcdefABCDEF", riga[i + 2])))) {
        if (c == '&') i += 2;
        while (i < fine) {
            unsigned char d = (unsigned char)riga[i];

            if (cifra(d) || (d < 0x80 && lettera(d)) || d == '.' || d == '\'') { i++; continue; }
            if ((d == '+' || d == '-') && i > 0 && (riga[i - 1] == 'e' || riga[i - 1] == 'E') &&
                !(riga[p->da] == '0' && p->da + 1 < fine && (riga[p->da + 1] | 0x20) == 'x')) {
                i++;
                continue;
            }
            break;
        }
        p->tipo = P_NUMERO;
        goto fatto;
    }

    if (L->dollaro_variabile && c == '$' && i + 1 < fine &&
        (lettera((unsigned char)riga[i + 1]) || riga[i + 1] == '$')) {
        i++;
        while (i < fine && riga[i] == '$') i++;
        while (i < fine && (lettera((unsigned char)riga[i]) || cifra((unsigned char)riga[i]))) i++;
        p->tipo = P_VARIABILE;
        goto fatto;
    }

    if (lettera(c)) {
        while (i < fine && (lettera((unsigned char)riga[i]) || cifra((unsigned char)riga[i]))) i++;
        if (L->dollaro_finale && i < fine && riga[i] == '$') i++;
        p->tipo = P_NOME;
        goto fatto;
    }

    if (e_operatore((char)c)) {
        /* "->" "::" "<<=" "&&" as one piece; "::" and "->" lead to members */
        i++;
        while (i < fine && e_operatore(riga[i]) && i - p->da < 3) i++;
        p->tipo = P_OPERATORE;
        goto fatto;
    }

    i++;
    p->tipo = P_SIMBOLO;

fatto:
    if (i <= p->da) i = p->da + 1;      /* never stand still */
    if (i > fine) i = fine;
    p->a = i;
    *pi = i;
    *stato = st;
}

/* =============================================================================
 * THE COLOURS OF CODE
 *
 * ! A NAME THE INDEX KNOWS GETS ITS KIND'S COLOUR. The line alone tells a
 * keyword from a name; whether `conto` is a variable, a type or a constant
 * only the declarations say - the reason the colours read the index.
 * ============================================================================= */
static unsigned int ruolo_di_nome(const Lingua *L, const ExcIndice *ix, const char *riga,
                                  unsigned int da, unsigned int a, unsigned int fine)
{
    unsigned int n = a - da, k = a;
    const ExcSimbolo *s;

    if (nella(L->chiavi, riga + da, n, L->senza_maiuscole)) return EX_CODE_KEYWORD;
    if (nella(L->tipi, riga + da, n, L->senza_maiuscole)) return EX_CODE_TYPE;
    if (nella(L->costanti, riga + da, n, L->senza_maiuscole)) return EX_CODE_CONSTANT;

    while (k < fine && (riga[k] == ' ' || riga[k] == '\t')) k++;
    if (k < fine && riga[k] == '(') return EX_CODE_FUNCTION;
    if (L->attributi_rust && k < fine && riga[k] == '!' &&
        (k + 1 >= fine || riga[k + 1] != '=')) return EX_CODE_FUNCTION;

    s = ix ? indice_cerca(ix, riga + da, n) : 0;
    if (s) switch (s->specie) {
        case EXC_FUNZIONE: case EXC_PROTOTIPO: case EXC_MACRO: return EX_CODE_FUNCTION;
        case EXC_VARIABILE: case EXC_PUNTATORE: case EXC_CAMPO:  return EX_CODE_VARIABLE;
        case EXC_CLASSE: case EXC_TIPO:                          return EX_CODE_TYPE;
        case EXC_COSTANTE:                                       return EX_CODE_CONSTANT;
        default: break;
    }
    /* a name in capitals is a constant almost everywhere (MAX_RIGHE, PI) */
    if (n > 1) {
        unsigned int j, maiuscole = 0;

        for (j = da; j < a; j++) {
            char ch = riga[j];

            if (ch >= 'a' && ch <= 'z') return EX_CODE_NORMAL;
            if (ch >= 'A' && ch <= 'Z') maiuscole++;
        }
        if (maiuscole && !L->senza_maiuscole) return EX_CODE_CONSTANT;
    }
    return EX_CODE_NORMAL;
}

unsigned int colora_codice(const Lingua *L, const ExcIndice *ix, const char *riga,
                           unsigned int da, unsigned int fine,
                           unsigned char *ruoli, unsigned int stato)
{
    unsigned int i = da;
    int pp = 0;
    Pezzo p;

    while (i < fine) {
        unsigned int ruolo;

        pezzo_dopo(L, riga, fine, &i, &stato, &p);
        if (p.tipo == P_FINE) break;
        switch (p.tipo) {
        case P_NOME:      ruolo = ruolo_di_nome(L, ix, riga, p.da, p.a, fine); break;
        case P_NUMERO:    ruolo = EX_CODE_NUMBER; break;
        case P_STRINGA:   ruolo = EX_CODE_STRING; break;
        case P_COMMENTO:  ruolo = EX_CODE_COMMENT; break;
        case P_PREPRO:    ruolo = EX_CODE_PREPROC; pp = (riga[p.da] == '#' && L->cancelletto); break;
        case P_OPERATORE: ruolo = EX_CODE_OPERATOR; break;
        case P_SIMBOLO:   ruolo = EX_CODE_SYMBOL; break;
        case P_VARIABILE: ruolo = EX_CODE_VARIABLE; break;
        case P_VITA:      ruolo = EX_CODE_TYPE; break;
        default:          ruolo = EX_CODE_NORMAL; break;
        }
        /* inside #define and #include the line is the preprocessor's, but a
         * file name stays a string and a comment a comment */
        if (pp && p.tipo != P_STRINGA && p.tipo != P_COMMENTO && p.tipo != P_SPAZIO)
            ruolo = EX_CODE_PREPROC;
        if (pp && p.tipo == P_OPERATORE && riga[p.da] == '<') {
            /* #include <stdio.h> */
            unsigned int k = p.da;

            while (k < fine && riga[k] != '>') k++;
            if (k < fine) {
                unsigned int j;

                for (j = p.da; j <= k; j++) ruoli[j] = EX_CODE_STRING;
                i = k + 1;
                continue;
            }
        }
        {
            unsigned int j;

            for (j = p.da; j < p.a; j++) ruoli[j] = (unsigned char)ruolo;
        }
    }
    /* A line comment that reached the end, a string that does not go on:
     * nothing is carried. A block comment, a raw string, a text block go on. */
    return stato;
}

unsigned int excodice_colora(void *dato, const char *riga, unsigned char *ruoli,
                             unsigned int stato)
{
    const ExcColora *c = (const ExcColora *)dato;
    unsigned int n = (unsigned int)strlen(riga);

    if (!c || c->lingua == EXC_TESTO) return 0;
    if (c->lingua == EXC_HTML) return colora_html(c, riga, ruoli, stato, 0, 0);
    if (c->lingua == EXC_PHP)  return colora_html(c, riga, ruoli, stato, 1, 0);
    return colora_codice(lingua_di(c->lingua), c->ix, riga, 0, n, ruoli, stato) & 0xFFu;
}

const char *excodice_versione(void) { return "0.003"; }
