/* =============================================================================
 * lib/excodice/guida.c - what an HTML tag, an attribute, a CSS property is,
 * written out with an example (excodice.so 0.002)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! THE USER, 17 December 2026: "quando in html scrivo sty mi suggerisce
 * style ma non mi fa vedere la sintassi, inoltre gli style in css non me li
 * fa vedere con un esempio completo". The box knew the names and nothing
 * else - C has signatures from the index, HTML and CSS have none in the
 * text. These tables are their signatures: the first line the syntax, the
 * second an example that works as written; the tip shows both while a row
 * is chosen. A CSS property also has the values the box offers after its
 * ':' (the keywords; numbers, colours and urls are the example's job).
 *
 * Lines stay under ~78 columns: the tip is cut at the area's width.
 * ============================================================================= */
#include "interno.h"

typedef struct {
    const char   *nome;
    const char   *guida;
    unsigned char vuoto;        /* a tag with no end tag; an attribute with no value */
} Voce;

/* ---- the tags --------------------------------------------------------------- */
static const Voce g_tag[] = {
    { "a", "<a href=\"indirizzo\">testo</a>   un collegamento\nes. <a href=\"pagina.html\" target=\"_blank\">Apri</a>", 0 },
    { "abbr", "<abbr title=\"per esteso\">sigla</abbr>\nes. <abbr title=\"HyperText Markup Language\">HTML</abbr>", 0 },
    { "address", "<address>contatti</address>\nes. <address>Via Roma 1, Milano<br>info@esempio.it</address>", 0 },
    { "area", "<area shape=\"rect\" coords=\"x1,y1,x2,y2\" href=\"...\" alt=\"...\">  (in <map>)\nes. <area shape=\"rect\" coords=\"0,0,50,50\" href=\"a.html\" alt=\"A\">", 1 },
    { "article", "<article> contenuto a se' </article>\nes. <article><h2>Titolo</h2><p>Testo...</p></article>", 0 },
    { "aside", "<aside> contenuto a lato </aside>\nes. <aside><h3>Vedi anche</h3><ul><li>...</li></ul></aside>", 0 },
    { "audio", "<audio src=\"file\" controls></audio>\nes. <audio controls><source src=\"brano.ogg\" type=\"audio/ogg\"></audio>", 0 },
    { "b", "<b>testo in grassetto</b>\nes. <p>Prezzo: <b>10 euro</b></p>", 0 },
    { "base", "<base href=\"indirizzo/\">   (in <head>: la base dei link relativi)\nes. <base href=\"https://esempio.it/docs/\">", 1 },
    { "blockquote", "<blockquote cite=\"fonte\">citazione</blockquote>\nes. <blockquote><p>Testo citato.</p></blockquote>", 0 },
    { "body", "<body> ... il contenuto visibile ... </body>\nes. <body><h1>Ciao</h1><p>Benvenuto</p></body>", 0 },
    { "br", "<br>   a capo dentro un testo\nes. Via Roma 1<br>Milano", 1 },
    { "button", "<button type=\"button|submit|reset\">testo</button>\nes. <button type=\"button\" onclick=\"saluta()\">Saluta</button>", 0 },
    { "canvas", "<canvas id=\"nome\" width=\"N\" height=\"N\"></canvas>\nes. <canvas id=\"disegno\" width=\"300\" height=\"150\"></canvas>", 0 },
    { "caption", "<caption>titolo della tabella</caption>   (primo in <table>)\nes. <table><caption>Prezzi</caption>...</table>", 0 },
    { "cite", "<cite>titolo di un'opera</cite>\nes. <p>Da <cite>I promessi sposi</cite></p>", 0 },
    { "code", "<code>codice</code>\nes. <p>Scrivi <code>ls -l</code> nel terminale</p>", 0 },
    { "col", "<col span=\"N\" style=\"...\">   (in <colgroup>)\nes. <colgroup><col span=\"2\" style=\"background: #eee\"></colgroup>", 1 },
    { "colgroup", "<colgroup> <col ...> </colgroup>\nes. <colgroup><col style=\"width: 40%\"><col></colgroup>", 0 },
    { "data", "<data value=\"valore\">testo</data>\nes. <data value=\"8001\">Mela</data>", 0 },
    { "datalist", "<datalist id=\"nome\"> <option value=\"...\"> </datalist>\nes. <input list=\"citta\"><datalist id=\"citta\"><option value=\"Roma\"></datalist>", 0 },
    { "dd", "<dd>descrizione</dd>   (in <dl>, dopo <dt>)\nes. <dl><dt>CPU</dt><dd>il processore</dd></dl>", 0 },
    { "del", "<del>testo tolto</del>\nes. <p>Prezzo: <del>20</del> 15 euro</p>", 0 },
    { "details", "<details><summary>titolo</summary> contenuto </details>\nes. <details><summary>Altro</summary><p>Testo nascosto</p></details>", 0 },
    { "dfn", "<dfn>termine definito</dfn>\nes. <p><dfn>HTML</dfn> e' il linguaggio delle pagine web.</p>", 0 },
    { "dialog", "<dialog id=\"nome\"> ... </dialog>   (showModal() in JavaScript)\nes. <dialog id=\"d\"><p>Salvato</p><button onclick=\"d.close()\">OK</button></dialog>", 0 },
    { "div", "<div class=\"nome\"> ... </div>   un blocco generico\nes. <div class=\"riquadro\" style=\"padding: 8px\">Testo</div>", 0 },
    { "dl", "<dl> <dt>termine</dt> <dd>descrizione</dd> </dl>\nes. <dl><dt>RAM</dt><dd>la memoria</dd></dl>", 0 },
    { "dt", "<dt>termine</dt>   (in <dl>)\nes. <dl><dt>RAM</dt><dd>la memoria</dd></dl>", 0 },
    { "em", "<em>testo enfatizzato</em>\nes. <p>Non <em>toccare</em> il cavo.</p>", 0 },
    { "embed", "<embed src=\"file\" type=\"tipo\" width=\"N\" height=\"N\">\nes. <embed src=\"guida.pdf\" type=\"application/pdf\" width=\"600\" height=\"400\">", 1 },
    { "fieldset", "<fieldset><legend>titolo</legend> campi </fieldset>\nes. <fieldset><legend>Dati</legend><input name=\"nome\"></fieldset>", 0 },
    { "figcaption", "<figcaption>didascalia</figcaption>   (in <figure>)\nes. <figure><img src=\"a.png\" alt=\"\"><figcaption>Foto</figcaption></figure>", 0 },
    { "figure", "<figure> immagine <figcaption>didascalia</figcaption> </figure>\nes. <figure><img src=\"a.png\" alt=\"Logo\"><figcaption>Logo</figcaption></figure>", 0 },
    { "footer", "<footer> fondo della pagina </footer>\nes. <footer><p>(C) 2026 Esempio</p></footer>", 0 },
    { "form", "<form action=\"indirizzo\" method=\"get|post\"> campi </form>\nes. <form action=\"/cerca\" method=\"get\"><input name=\"q\"><button>Cerca</button></form>", 0 },
    { "h1", "<h1>titolo principale</h1>   (h1 il piu' grande ... h6)\nes. <h1>Benvenuto</h1>", 0 },
    { "h2", "<h2>titolo di sezione</h2>\nes. <h2>Come si installa</h2>", 0 },
    { "h3", "<h3>sottotitolo</h3>\nes. <h3>Requisiti</h3>", 0 },
    { "h4", "<h4>sottotitolo</h4>\nes. <h4>Note</h4>", 0 },
    { "h5", "<h5>sottotitolo</h5>\nes. <h5>Dettagli</h5>", 0 },
    { "h6", "<h6>sottotitolo</h6>\nes. <h6>Altro</h6>", 0 },
    { "head", "<head> <meta> <title> <link> <style> </head>\nes. <head><meta charset=\"utf-8\"><title>Pagina</title></head>", 0 },
    { "header", "<header> testata </header>\nes. <header><h1>Il mio sito</h1><nav>...</nav></header>", 0 },
    { "hr", "<hr>   una linea che separa\nes. <p>Prima parte</p><hr><p>Seconda parte</p>", 1 },
    { "html", "<!DOCTYPE html> <html lang=\"it\"> <head>...</head> <body>...</body> </html>\nes. <html lang=\"it\"><head><title>T</title></head><body></body></html>", 0 },
    { "i", "<i>testo in corsivo</i>\nes. <p>Il nome latino e' <i>Felis catus</i></p>", 0 },
    { "iframe", "<iframe src=\"indirizzo\" width=\"N\" height=\"N\"></iframe>\nes. <iframe src=\"mappa.html\" width=\"400\" height=\"300\" title=\"Mappa\"></iframe>", 0 },
    { "img", "<img src=\"file\" alt=\"descrizione\" width=\"N\" height=\"N\">\nes. <img src=\"logo.png\" alt=\"Logo\" width=\"64\" height=\"64\">", 1 },
    { "input", "<input type=\"text|number|email|password|checkbox|...\" name=\"nome\">\nes. <input type=\"email\" name=\"posta\" placeholder=\"nome@esempio.it\" required>", 1 },
    { "ins", "<ins>testo aggiunto</ins>\nes. <p>Consegna <del>lunedi'</del> <ins>martedi'</ins></p>", 0 },
    { "kbd", "<kbd>tasto</kbd>\nes. <p>Premi <kbd>Ctrl</kbd>+<kbd>S</kbd> per salvare</p>", 0 },
    { "label", "<label for=\"id-campo\">testo</label>\nes. <label for=\"nome\">Nome</label> <input id=\"nome\" name=\"nome\">", 0 },
    { "legend", "<legend>titolo</legend>   (primo in <fieldset>)\nes. <fieldset><legend>Indirizzo</legend>...</fieldset>", 0 },
    { "li", "<li>voce</li>   (in <ul> o <ol>)\nes. <ul><li>Pane</li><li>Latte</li></ul>", 0 },
    { "link", "<link rel=\"stylesheet\" href=\"file.css\">   (in <head>)\nes. <link rel=\"stylesheet\" href=\"stile.css\">", 1 },
    { "main", "<main> il contenuto principale </main>\nes. <main><h1>Articolo</h1><p>...</p></main>", 0 },
    { "map", "<map name=\"nome\"> <area ...> </map>\nes. <img src=\"a.png\" usemap=\"#m\"><map name=\"m\"><area ...></map>", 0 },
    { "mark", "<mark>testo evidenziato</mark>\nes. <p>Ricorda: <mark>scade domani</mark></p>", 0 },
    { "menu", "<menu> <li>voce</li> </menu>\nes. <menu><li><button>Copia</button></li></menu>", 0 },
    { "meta", "<meta charset=\"utf-8\">  <meta name=\"...\" content=\"...\">\nes. <meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">", 1 },
    { "meter", "<meter value=\"N\" min=\"N\" max=\"N\"></meter>\nes. Disco: <meter value=\"0.7\" min=\"0\" max=\"1\">70%</meter>", 0 },
    { "nav", "<nav> collegamenti di navigazione </nav>\nes. <nav><a href=\"/\">Home</a> | <a href=\"/info\">Info</a></nav>", 0 },
    { "noscript", "<noscript> se JavaScript e' spento </noscript>\nes. <noscript><p>Questa pagina vuole JavaScript.</p></noscript>", 0 },
    { "object", "<object data=\"file\" type=\"tipo\" width=\"N\" height=\"N\"></object>\nes. <object data=\"guida.pdf\" type=\"application/pdf\" width=\"600\" height=\"400\"></object>", 0 },
    { "ol", "<ol start=\"N\" type=\"1|a|A|i|I\"> <li>...</li> </ol>   elenco numerato\nes. <ol><li>Apri</li><li>Scrivi</li><li>Salva</li></ol>", 0 },
    { "optgroup", "<optgroup label=\"gruppo\"> <option>...</option> </optgroup>\nes. <select><optgroup label=\"Frutta\"><option>Mela</option></optgroup></select>", 0 },
    { "option", "<option value=\"valore\" selected>testo</option>   (in <select>)\nes. <select name=\"c\"><option value=\"r\">Rosso</option></select>", 0 },
    { "output", "<output name=\"nome\" for=\"campi\">risultato</output>\nes. <output name=\"totale\" for=\"a b\">0</output>", 0 },
    { "p", "<p>un paragrafo</p>\nes. <p class=\"nota\">Testo del paragrafo.</p>", 0 },
    { "picture", "<picture> <source srcset=\"...\" media=\"...\"> <img ...> </picture>\nes. <picture><source srcset=\"g.webp\" type=\"image/webp\"><img src=\"g.jpg\" alt=\"\"></picture>", 0 },
    { "pre", "<pre>testo preformattato (spazi e a capo restano)</pre>\nes. <pre>riga 1\n    riga 2</pre>", 0 },
    { "progress", "<progress value=\"N\" max=\"N\"></progress>\nes. <progress value=\"30\" max=\"100\">30%</progress>", 0 },
    { "q", "<q>citazione breve</q>\nes. <p>Disse: <q>arrivo subito</q></p>", 0 },
    { "s", "<s>testo non piu' valido</s>\nes. <p><s>Esaurito</s> Di nuovo disponibile</p>", 0 },
    { "samp", "<samp>uscita di un programma</samp>\nes. <p>Risponde <samp>File non trovato</samp></p>", 0 },
    { "script", "<script> codice JavaScript </script>   oppure <script src=\"file.js\"></script>\nes. <script>document.title = \"Ciao\";</script>", 0 },
    { "section", "<section> una sezione con titolo </section>\nes. <section><h2>Contatti</h2><p>...</p></section>", 0 },
    { "select", "<select name=\"nome\"> <option value=\"...\">...</option> </select>\nes. <select name=\"colore\"><option value=\"r\">Rosso</option><option value=\"v\">Verde</option></select>", 0 },
    { "small", "<small>testo piccolo</small>\nes. <p><small>IVA inclusa</small></p>", 0 },
    { "source", "<source src=\"file\" type=\"tipo\">   (in <audio>, <video>, <picture>)\nes. <video controls><source src=\"film.webm\" type=\"video/webm\"></video>", 1 },
    { "span", "<span class=\"nome\">testo</span>   un pezzo di testo\nes. <p>Stato: <span style=\"color: green\">attivo</span></p>", 0 },
    { "strong", "<strong>testo importante</strong>\nes. <p><strong>Attenzione:</strong> spegnere prima.</p>", 0 },
    { "style", "<style> selettore { proprieta: valore; } </style>   (in <head>)\nes. <style> p { color: #336699; margin: 4px 0; } .nota { font-weight: bold; } </style>", 0 },
    { "sub", "<sub>pedice</sub>\nes. <p>H<sub>2</sub>O</p>", 0 },
    { "summary", "<summary>titolo</summary>   (primo in <details>)\nes. <details><summary>Altro</summary><p>...</p></details>", 0 },
    { "sup", "<sup>apice</sup>\nes. <p>10<sup>3</sup> = 1000</p>", 0 },
    { "svg", "<svg width=\"N\" height=\"N\" viewBox=\"0 0 N N\"> forme </svg>\nes. <svg width=\"20\" height=\"20\"><circle cx=\"10\" cy=\"10\" r=\"8\" fill=\"red\"/></svg>", 0 },
    { "table", "<table> <tr> <th>...</th> </tr> <tr> <td>...</td> </tr> </table>\nes. <table><tr><th>Nome</th><th>Eta'</th></tr><tr><td>Anna</td><td>30</td></tr></table>", 0 },
    { "tbody", "<tbody> <tr>...</tr> </tbody>   (il corpo di <table>)\nes. <table><thead>...</thead><tbody><tr><td>1</td></tr></tbody></table>", 0 },
    { "td", "<td colspan=\"N\" rowspan=\"N\">cella</td>   (in <tr>)\nes. <tr><td>Anna</td><td>30</td></tr>", 0 },
    { "template", "<template id=\"nome\"> contenuto da copiare </template>\nes. <template id=\"riga\"><tr><td></td></tr></template>", 0 },
    { "textarea", "<textarea name=\"nome\" rows=\"N\" cols=\"N\">testo</textarea>\nes. <textarea name=\"note\" rows=\"4\" cols=\"40\" placeholder=\"Scrivi...\"></textarea>", 0 },
    { "tfoot", "<tfoot> <tr>...</tr> </tfoot>   (il fondo di <table>)\nes. <tfoot><tr><td>Totale</td><td>42</td></tr></tfoot>", 0 },
    { "th", "<th scope=\"col|row\">intestazione</th>   (in <tr>)\nes. <tr><th scope=\"col\">Nome</th><th scope=\"col\">Eta'</th></tr>", 0 },
    { "thead", "<thead> <tr> <th>...</th> </tr> </thead>\nes. <table><thead><tr><th>Nome</th></tr></thead>...</table>", 0 },
    { "time", "<time datetime=\"AAAA-MM-GG\">data</time>\nes. <p>Uscita il <time datetime=\"2026-12-17\">17 dicembre</time></p>", 0 },
    { "title", "<title>titolo della scheda</title>   (in <head>)\nes. <head><title>La mia pagina</title></head>", 0 },
    { "tr", "<tr> <td>...</td> </tr>   una riga di <table>\nes. <tr><td>Anna</td><td>30</td></tr>", 0 },
    { "track", "<track src=\"file.vtt\" kind=\"subtitles\" srclang=\"it\" label=\"...\">\nes. <video src=\"f.webm\"><track src=\"it.vtt\" kind=\"subtitles\" srclang=\"it\" label=\"Italiano\"></video>", 1 },
    { "u", "<u>testo sottolineato</u>\nes. <p><u>Nota bene</u></p>", 0 },
    { "ul", "<ul> <li>voce</li> </ul>   elenco puntato\nes. <ul><li>Pane</li><li>Latte</li></ul>", 0 },
    { "var", "<var>variabile</var>\nes. <p>L'area e' <var>b</var> x <var>h</var></p>", 0 },
    { "video", "<video src=\"file\" width=\"N\" controls></video>\nes. <video width=\"320\" controls><source src=\"film.webm\" type=\"video/webm\"></video>", 0 },
    { "wbr", "<wbr>   dove una parola lunga puo' andare a capo\nes. <p>super<wbr>calli<wbr>fragilistico</p>", 1 },
    { 0, 0, 0 }
};

/* ---- the attributes -------------------------------------------------------- */
static const Voce g_attributo[] = {
    { "accept", "accept=\"tipi\"   (input type=\"file\")\nes. <input type=\"file\" accept=\"image/png, image/jpeg\">", 0 },
    { "action", "action=\"indirizzo\"   dove va il modulo   (form)\nes. <form action=\"/invia\" method=\"post\">", 0 },
    { "alt", "alt=\"descrizione\"   il testo al posto dell'immagine   (img, area)\nes. <img src=\"gatto.jpg\" alt=\"Un gatto che dorme\">", 0 },
    { "async", "async   lo script si scarica senza fermare la pagina   (script)\nes. <script src=\"stat.js\" async></script>", 1 },
    { "autocomplete", "autocomplete=\"on|off|name|email|...\"\nes. <input name=\"posta\" autocomplete=\"email\">", 0 },
    { "autofocus", "autofocus   il campo prende la tastiera all'apertura\nes. <input name=\"q\" autofocus>", 1 },
    { "charset", "charset=\"codifica\"   (meta)\nes. <meta charset=\"utf-8\">", 0 },
    { "checked", "checked   gia' scelto   (input checkbox, radio)\nes. <input type=\"checkbox\" name=\"news\" checked>", 1 },
    { "class", "class=\"nome altro\"   le classi del CSS\nes. <p class=\"nota importante\">...</p>   e nel CSS  .nota { color: gray; }", 0 },
    { "cols", "cols=\"N\"   larghezza in caratteri   (textarea)\nes. <textarea rows=\"4\" cols=\"40\"></textarea>", 0 },
    { "colspan", "colspan=\"N\"   la cella occupa N colonne   (td, th)\nes. <td colspan=\"2\">Totale</td>", 0 },
    { "content", "content=\"valore\"   (meta)\nes. <meta name=\"description\" content=\"La mia pagina\">", 0 },
    { "contenteditable", "contenteditable=\"true|false\"   il testo si puo' modificare\nes. <div contenteditable=\"true\">Scrivi qui</div>", 0 },
    { "controls", "controls   i comandi play, pausa, volume   (audio, video)\nes. <video src=\"film.webm\" controls></video>", 1 },
    { "data-", "data-nome=\"valore\"   un dato tuo, letto da JavaScript (dataset.nome)\nes. <li data-codice=\"42\">Mela</li>", 0 },
    { "defer", "defer   lo script parte a pagina caricata   (script)\nes. <script src=\"app.js\" defer></script>", 1 },
    { "dir", "dir=\"ltr|rtl|auto\"   il verso del testo\nes. <p dir=\"rtl\">...</p>", 0 },
    { "disabled", "disabled   spento, non si usa\nes. <button disabled>Invia</button>", 1 },
    { "download", "download=\"nome\"   il collegamento scarica il file   (a)\nes. <a href=\"listino.pdf\" download=\"listino-2026.pdf\">Scarica</a>", 0 },
    { "draggable", "draggable=\"true|false\"\nes. <img src=\"a.png\" alt=\"\" draggable=\"false\">", 0 },
    { "enctype", "enctype=\"multipart/form-data|...\"   (form con file)\nes. <form action=\"/carica\" method=\"post\" enctype=\"multipart/form-data\">", 0 },
    { "for", "for=\"id-campo\"   l'etichetta di quel campo   (label)\nes. <label for=\"nome\">Nome</label><input id=\"nome\">", 0 },
    { "form", "form=\"id-modulo\"   il campo appartiene a quel <form>\nes. <button form=\"dati\">Invia</button>", 0 },
    { "height", "height=\"N\"   altezza in pixel   (img, video, canvas, iframe...)\nes. <img src=\"a.png\" alt=\"\" width=\"100\" height=\"50\">", 0 },
    { "hidden", "hidden   non si vede\nes. <p id=\"msg\" hidden>Salvato</p>", 1 },
    { "href", "href=\"indirizzo\"   (a, link, area, base)\nes. <a href=\"https://esempio.it/pagina.html\">Vai</a>   <a href=\"#capitolo2\">", 0 },
    { "hreflang", "hreflang=\"lingua\"   la lingua della pagina collegata\nes. <a href=\"en/\" hreflang=\"en\">English</a>", 0 },
    { "http-equiv", "http-equiv=\"refresh|content-type|...\"   (meta)\nes. <meta http-equiv=\"refresh\" content=\"30\">", 0 },
    { "id", "id=\"nome\"   un nome unico nella pagina (CSS #nome, JavaScript, link #nome)\nes. <div id=\"menu\">...</div>   e nel CSS  #menu { width: 200px; }", 0 },
    { "lang", "lang=\"it|en|...\"   la lingua del testo\nes. <html lang=\"it\">", 0 },
    { "list", "list=\"id-datalist\"   i suggerimenti del campo   (input)\nes. <input list=\"citta\" name=\"citta\">", 0 },
    { "loop", "loop   ricomincia alla fine   (audio, video)\nes. <audio src=\"musica.ogg\" controls loop></audio>", 1 },
    { "max", "max=\"N\"   il valore piu' alto   (input number, range, date; meter, progress)\nes. <input type=\"number\" name=\"q\" min=\"1\" max=\"10\">", 0 },
    { "maxlength", "maxlength=\"N\"   al massimo N caratteri\nes. <input name=\"cap\" maxlength=\"5\">", 0 },
    { "media", "media=\"condizione\"   (link, source, style)\nes. <link rel=\"stylesheet\" href=\"stampa.css\" media=\"print\">", 0 },
    { "method", "method=\"get|post\"   come si manda il modulo   (form)\nes. <form action=\"/invia\" method=\"post\">", 0 },
    { "min", "min=\"N\"   il valore piu' basso\nes. <input type=\"number\" name=\"eta\" min=\"0\" max=\"120\">", 0 },
    { "multiple", "multiple   piu' scelte   (select, input file/email)\nes. <input type=\"file\" name=\"foto\" multiple>", 1 },
    { "muted", "muted   senza audio   (audio, video)\nes. <video src=\"intro.webm\" autoplay muted></video>", 1 },
    { "name", "name=\"nome\"   il nome con cui il campo arriva al server\nes. <input type=\"text\" name=\"cognome\">", 0 },
    { "novalidate", "novalidate   il modulo non controlla i campi   (form)\nes. <form action=\"/invia\" novalidate>", 1 },
    { "onblur", "onblur=\"codice\"   quando il campo perde la tastiera\nes. <input name=\"cap\" onblur=\"controlla(this)\">", 0 },
    { "onchange", "onchange=\"codice\"   quando il valore cambia\nes. <select onchange=\"scegli(this.value)\">...</select>", 0 },
    { "onclick", "onclick=\"codice\"   al clic\nes. <button onclick=\"alert('Ciao')\">Saluta</button>", 0 },
    { "onfocus", "onfocus=\"codice\"   quando il campo prende la tastiera\nes. <input onfocus=\"this.select()\">", 0 },
    { "oninput", "oninput=\"codice\"   a ogni tasto nel campo\nes. <input oninput=\"conta(this.value.length)\">", 0 },
    { "onkeydown", "onkeydown=\"codice\"   un tasto premuto\nes. <input onkeydown=\"if (event.key === 'Enter') cerca()\">", 0 },
    { "onkeyup", "onkeyup=\"codice\"   un tasto rilasciato\nes. <input onkeyup=\"aggiorna()\">", 0 },
    { "onload", "onload=\"codice\"   a caricamento finito   (body, img...)\nes. <body onload=\"avvia()\">", 0 },
    { "onmouseover", "onmouseover=\"codice\"   il puntatore entra\nes. <img src=\"a.png\" alt=\"\" onmouseover=\"this.src='b.png'\">", 0 },
    { "onsubmit", "onsubmit=\"codice\"   all'invio del modulo (return false lo ferma)\nes. <form onsubmit=\"return controlla()\">", 0 },
    { "pattern", "pattern=\"espressione regolare\"   il formato richiesto\nes. <input name=\"cap\" pattern=\"[0-9]{5}\" title=\"5 cifre\">", 0 },
    { "placeholder", "placeholder=\"suggerimento\"   il testo grigio nel campo vuoto\nes. <input name=\"posta\" placeholder=\"nome@esempio.it\">", 0 },
    { "poster", "poster=\"immagine\"   l'immagine prima del play   (video)\nes. <video src=\"f.webm\" poster=\"copertina.jpg\" controls></video>", 0 },
    { "readonly", "readonly   si legge, non si modifica\nes. <input name=\"codice\" value=\"A42\" readonly>", 1 },
    { "rel", "rel=\"stylesheet|icon|noopener|...\"   (link, a)\nes. <link rel=\"icon\" href=\"icona.png\">", 0 },
    { "required", "required   il campo e' obbligatorio\nes. <input name=\"nome\" required>", 1 },
    { "rows", "rows=\"N\"   altezza in righe   (textarea)\nes. <textarea name=\"note\" rows=\"5\" cols=\"40\"></textarea>", 0 },
    { "rowspan", "rowspan=\"N\"   la cella occupa N righe   (td, th)\nes. <td rowspan=\"2\">Lunedi'</td>", 0 },
    { "selected", "selected   la voce gia' scelta   (option)\nes. <option value=\"it\" selected>Italiano</option>", 1 },
    { "size", "size=\"N\"   larghezza in caratteri (input), righe visibili (select)\nes. <input name=\"cap\" size=\"5\">", 0 },
    { "span", "span=\"N\"   quante colonne   (col, colgroup)\nes. <col span=\"2\" style=\"background: #eee\">", 0 },
    { "src", "src=\"file\"   (img, script, audio, video, iframe, source...)\nes. <img src=\"immagini/logo.png\" alt=\"Logo\">", 0 },
    { "srcset", "srcset=\"file larghezza, ...\"   immagini per schermi diversi\nes. <img src=\"a.jpg\" srcset=\"a.jpg 1x, a@2x.jpg 2x\" alt=\"\">", 0 },
    { "start", "start=\"N\"   il primo numero   (ol)\nes. <ol start=\"5\"><li>quinto</li></ol>", 0 },
    { "step", "step=\"N\"   il passo   (input number, range)\nes. <input type=\"number\" name=\"prezzo\" step=\"0.01\">", 0 },
    { "style", "style=\"proprieta: valore; proprieta: valore\"   il CSS di questo elemento\nes. <p style=\"color: #336699; font-size: 14px; margin: 4px 0\">Testo</p>", 0 },
    { "tabindex", "tabindex=\"N\"   l'ordine col tasto Tab (-1 mai)\nes. <div tabindex=\"0\">Si raggiunge con Tab</div>", 0 },
    { "target", "target=\"_blank|_self|_parent|_top|nome\"   dove si apre   (a, form)\nes. <a href=\"guida.html\" target=\"_blank\">Guida</a>", 0 },
    { "title", "title=\"testo\"   il suggerimento sotto il puntatore\nes. <abbr title=\"Repubblica Italiana\">RI</abbr>", 0 },
    { "type", "type=\"...\"   (input: text number email password checkbox radio file date...)\nes. <input type=\"password\" name=\"pw\">   <button type=\"submit\">", 0 },
    { "value", "value=\"valore\"   il valore del campo o dell'opzione\nes. <input type=\"text\" name=\"citta\" value=\"Roma\">", 0 },
    { "width", "width=\"N\"   larghezza in pixel   (img, video, canvas, iframe...)\nes. <img src=\"a.png\" alt=\"\" width=\"120\" height=\"80\">", 0 },
    { 0, 0, 0 }
};

/* ---- CSS: the property, its syntax and example, its keyword values ---------- */
typedef struct {
    const char *nome;
    const char *guida;
    const char *valori;         /* keywords, space separated */
} Css;

#define COLORI "transparent currentcolor black white red green blue yellow orange gray silver navy teal maroon purple"
#define LARGO  "auto 0 100% 50% fit-content max-content min-content"
static const Css g_css[] = {
    { "align-content", "align-content: <come>;   (flex/grid: le righe)\nes. align-content: space-between;", "normal start end center flex-start flex-end space-between space-around space-evenly stretch" },
    { "align-items", "align-items: <come>;   (flex/grid: in verticale)\nes. .barra { display: flex; align-items: center; }", "normal stretch start end center flex-start flex-end baseline" },
    { "align-self", "align-self: <come>;   un elemento nel suo flex/grid\nes. align-self: flex-end;", "auto normal stretch start end center flex-start flex-end baseline" },
    { "animation", "animation: <nome> <durata> <andamento> <ritardo> <ripetizioni>;\nes. animation: lampeggia 1s ease-in-out 0s infinite;   (con @keyframes lampeggia)", "none infinite ease ease-in ease-out ease-in-out linear alternate forwards" },
    { "background", "background: <colore> <immagine> <ripeti> <posizione>;\nes. background: #f0f0f0 url(\"sfondo.png\") no-repeat center;", "none transparent no-repeat repeat repeat-x repeat-y center top bottom left right " COLORI },
    { "background-color", "background-color: <colore>;\nes. background-color: #fffbe6;   background-color: rgba(0, 0, 0, 0.5);", COLORI },
    { "background-image", "background-image: url(\"file\") | linear-gradient(...);\nes. background-image: linear-gradient(to bottom, #ffffff, #dddddd);", "none url(\"\") linear-gradient() radial-gradient()" },
    { "background-position", "background-position: <x> <y>;\nes. background-position: center top;   background-position: 10px 20px;", "center top bottom left right" },
    { "background-repeat", "background-repeat: <come>;\nes. background-repeat: no-repeat;", "repeat no-repeat repeat-x repeat-y space round" },
    { "background-size", "background-size: <misura> | cover | contain;\nes. background-size: cover;   background-size: 100px auto;", "auto cover contain" },
    { "border", "border: <spessore> <stile> <colore>;\nes. border: 1px solid #888888;", "none solid dashed dotted double groove ridge inset outset thin medium thick " COLORI },
    { "border-bottom", "border-bottom: <spessore> <stile> <colore>;\nes. border-bottom: 2px dashed red;", "none solid dashed dotted double " COLORI },
    { "border-collapse", "border-collapse: collapse | separate;   (table)\nes. table { border-collapse: collapse; }", "collapse separate" },
    { "border-color", "border-color: <colore> [<colore> ...];\nes. border-color: #cccccc;", COLORI },
    { "border-left", "border-left: <spessore> <stile> <colore>;\nes. border-left: 4px solid #3366cc;", "none solid dashed dotted double " COLORI },
    { "border-radius", "border-radius: <raggio> [<raggio> ...];   angoli arrotondati\nes. border-radius: 6px;   border-radius: 50%;   (un cerchio)", "0 50%" },
    { "border-right", "border-right: <spessore> <stile> <colore>;\nes. border-right: 1px solid #ddd;", "none solid dashed dotted double " COLORI },
    { "border-spacing", "border-spacing: <misura>;   (table separate)\nes. border-spacing: 4px;", "0" },
    { "border-style", "border-style: <stile>;\nes. border-style: dotted;", "none solid dashed dotted double groove ridge inset outset hidden" },
    { "border-top", "border-top: <spessore> <stile> <colore>;\nes. border-top: 1px solid #ccc;", "none solid dashed dotted double " COLORI },
    { "border-width", "border-width: <spessore> [<spessore> ...];\nes. border-width: 2px 0;", "thin medium thick 0" },
    { "bottom", "bottom: <misura>;   (con position)\nes. .fondo { position: fixed; bottom: 0; left: 0; }", "auto 0" },
    { "box-shadow", "box-shadow: <x> <y> <sfumatura> <estensione> <colore>;\nes. box-shadow: 2px 2px 6px 0 rgba(0, 0, 0, 0.3);", "none inset" },
    { "box-sizing", "box-sizing: content-box | border-box;\nes. * { box-sizing: border-box; }   (width comprende padding e bordo)", "content-box border-box" },
    { "clear", "clear: left | right | both | none;\nes. .fine { clear: both; }", "none left right both" },
    { "color", "color: <colore>;   il colore del testo\nes. color: #336699;   color: rgb(51, 102, 153);   color: red;", COLORI },
    { "column-gap", "column-gap: <misura>;   (grid, flex, colonne)\nes. column-gap: 16px;", "normal 0" },
    { "columns", "columns: <numero> <larghezza>;   testo su piu' colonne\nes. columns: 2 200px;", "auto" },
    { "content", "content: \"testo\";   (::before e ::after)\nes. .nota::before { content: \"Nota: \"; font-weight: bold; }", "none normal \"\" attr() counter()" },
    { "cursor", "cursor: <puntatore>;\nes. button { cursor: pointer; }", "auto default pointer text move wait help crosshair not-allowed grab" },
    { "display", "display: <come>;\nes. .barra { display: flex; gap: 8px; }   .nascosto { display: none; }", "block inline inline-block flex inline-flex grid inline-grid none table table-cell list-item contents" },
    { "flex", "flex: <cresce> <cala> <base>;\nes. .colonna { flex: 1 1 200px; }", "none auto 1" },
    { "flex-direction", "flex-direction: row | column | row-reverse | column-reverse;\nes. .pila { display: flex; flex-direction: column; }", "row row-reverse column column-reverse" },
    { "flex-wrap", "flex-wrap: nowrap | wrap | wrap-reverse;\nes. .galleria { display: flex; flex-wrap: wrap; }", "nowrap wrap wrap-reverse" },
    { "float", "float: left | right | none;\nes. img.destra { float: right; margin: 0 0 8px 8px; }", "none left right" },
    { "font", "font: <stile> <peso> <misura>/<interlinea> <famiglia>;\nes. font: italic bold 14px/1.4 \"DejaVu Sans\", sans-serif;", "normal italic bold small medium large serif sans-serif monospace" },
    { "font-family", "font-family: \"nome\", <generico>;\nes. font-family: \"DejaVu Sans\", Arial, sans-serif;", "serif sans-serif monospace cursive system-ui" },
    { "font-size", "font-size: <misura>;\nes. font-size: 14px;   font-size: 1.2em;   font-size: small;", "xx-small x-small small medium large x-large xx-large smaller larger" },
    { "font-style", "font-style: normal | italic | oblique;\nes. em { font-style: italic; }", "normal italic oblique" },
    { "font-weight", "font-weight: normal | bold | 100..900;\nes. font-weight: bold;   font-weight: 600;", "normal bold bolder lighter 100 300 400 600 700 900" },
    { "gap", "gap: <righe> <colonne>;   (grid, flex)\nes. .griglia { display: grid; gap: 8px 16px; }", "normal 0" },
    { "grid-area", "grid-area: <nome> | <riga> / <colonna> / <fine riga> / <fine colonna>;\nes. .testata { grid-area: 1 / 1 / 2 / 3; }", "auto" },
    { "grid-column", "grid-column: <inizio> / <fine>;\nes. grid-column: 1 / span 2;", "auto span" },
    { "grid-row", "grid-row: <inizio> / <fine>;\nes. grid-row: 2 / 4;", "auto span" },
    { "grid-template-columns", "grid-template-columns: <colonne>;\nes. grid-template-columns: 200px 1fr 1fr;   repeat(3, 1fr);", "none auto repeat() minmax() 1fr" },
    { "grid-template-rows", "grid-template-rows: <righe>;\nes. grid-template-rows: auto 1fr auto;", "none auto repeat() minmax() 1fr" },
    { "height", "height: <misura>;\nes. height: 200px;   height: 100%;   height: 50vh;", LARGO },
    { "justify-content", "justify-content: <come>;   (flex/grid: in orizzontale)\nes. .barra { display: flex; justify-content: space-between; }", "normal start end center flex-start flex-end left right space-between space-around space-evenly stretch" },
    { "left", "left: <misura>;   (con position)\nes. .menu { position: absolute; left: 0; top: 40px; }", "auto 0" },
    { "letter-spacing", "letter-spacing: <misura>;\nes. letter-spacing: 0.1em;", "normal" },
    { "line-height", "line-height: <numero> | <misura>;   l'interlinea\nes. line-height: 1.5;", "normal" },
    { "list-style", "list-style: <tipo> <posizione> <immagine>;\nes. ul.pulito { list-style: none; padding: 0; }", "none disc circle square decimal lower-alpha upper-alpha lower-roman inside outside" },
    { "list-style-type", "list-style-type: <tipo>;\nes. ol { list-style-type: upper-roman; }", "none disc circle square decimal decimal-leading-zero lower-alpha upper-alpha lower-roman upper-roman" },
    { "margin", "margin: <sopra> <destra> <sotto> <sinistra>;   (1, 2, 3 o 4 valori)\nes. margin: 10px;   margin: 0 auto;   (centra un blocco largo meno della pagina)", "auto 0" },
    { "margin-bottom", "margin-bottom: <misura>;\nes. p { margin-bottom: 12px; }", "auto 0" },
    { "margin-left", "margin-left: <misura>;\nes. margin-left: 20px;", "auto 0" },
    { "margin-right", "margin-right: <misura>;\nes. margin-right: auto;", "auto 0" },
    { "margin-top", "margin-top: <misura>;\nes. h2 { margin-top: 24px; }", "auto 0" },
    { "max-height", "max-height: <misura>;\nes. .elenco { max-height: 300px; overflow-y: auto; }", "none " LARGO },
    { "max-width", "max-width: <misura>;\nes. img { max-width: 100%; }   main { max-width: 800px; margin: 0 auto; }", "none " LARGO },
    { "min-height", "min-height: <misura>;\nes. min-height: 100vh;", LARGO },
    { "min-width", "min-width: <misura>;\nes. button { min-width: 80px; }", LARGO },
    { "object-fit", "object-fit: <come>;   (img, video nel loro riquadro)\nes. img.anteprima { width: 100px; height: 100px; object-fit: cover; }", "fill contain cover none scale-down" },
    { "opacity", "opacity: <0..1>;\nes. .spento { opacity: 0.5; }", "0 0.5 1" },
    { "outline", "outline: <spessore> <stile> <colore>;   fuori dal bordo\nes. input:focus { outline: 2px solid #3366cc; }", "none solid dashed dotted " COLORI },
    { "overflow", "overflow: visible | hidden | scroll | auto;\nes. .riquadro { height: 200px; overflow: auto; }", "visible hidden clip scroll auto" },
    { "overflow-x", "overflow-x: visible | hidden | scroll | auto;\nes. pre { overflow-x: auto; }", "visible hidden clip scroll auto" },
    { "overflow-y", "overflow-y: visible | hidden | scroll | auto;\nes. .elenco { overflow-y: scroll; }", "visible hidden clip scroll auto" },
    { "padding", "padding: <sopra> <destra> <sotto> <sinistra>;   (1, 2, 3 o 4 valori)\nes. padding: 8px 16px;", "0" },
    { "padding-bottom", "padding-bottom: <misura>;\nes. padding-bottom: 10px;", "0" },
    { "padding-left", "padding-left: <misura>;\nes. ul { padding-left: 20px; }", "0" },
    { "padding-right", "padding-right: <misura>;\nes. padding-right: 10px;", "0" },
    { "padding-top", "padding-top: <misura>;\nes. padding-top: 4px;", "0" },
    { "pointer-events", "pointer-events: auto | none;\nes. .velo { pointer-events: none; }", "auto none" },
    { "position", "position: static | relative | absolute | fixed | sticky;\nes. .testata { position: sticky; top: 0; }", "static relative absolute fixed sticky" },
    { "right", "right: <misura>;   (con position)\nes. .chiudi { position: absolute; right: 8px; top: 8px; }", "auto 0" },
    { "row-gap", "row-gap: <misura>;   (grid, flex)\nes. row-gap: 12px;", "normal 0" },
    { "table-layout", "table-layout: auto | fixed;\nes. table { table-layout: fixed; width: 100%; }", "auto fixed" },
    { "text-align", "text-align: left | right | center | justify;\nes. h1 { text-align: center; }", "left right center justify start end" },
    { "text-decoration", "text-decoration: <linea> <stile> <colore>;\nes. a { text-decoration: none; }   a:hover { text-decoration: underline; }", "none underline overline line-through solid dashed dotted wavy" },
    { "text-indent", "text-indent: <misura>;   rientro della prima riga\nes. p { text-indent: 2em; }", "0" },
    { "text-overflow", "text-overflow: clip | ellipsis;   (con overflow: hidden)\nes. .nome { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }", "clip ellipsis" },
    { "text-shadow", "text-shadow: <x> <y> <sfumatura> <colore>;\nes. text-shadow: 1px 1px 2px #000000;", "none" },
    { "text-transform", "text-transform: none | uppercase | lowercase | capitalize;\nes. .sigla { text-transform: uppercase; }", "none uppercase lowercase capitalize" },
    { "top", "top: <misura>;   (con position)\nes. .menu { position: absolute; top: 100%; left: 0; }", "auto 0" },
    { "transform", "transform: <funzione> [<funzione> ...];\nes. transform: rotate(45deg) scale(1.2);   transform: translate(10px, 0);", "none translate() rotate() scale() skew() matrix()" },
    { "transition", "transition: <proprieta> <durata> <andamento> <ritardo>;\nes. transition: background-color 0.3s ease;", "none all ease ease-in ease-out ease-in-out linear" },
    { "vertical-align", "vertical-align: <come>;   (inline, celle)\nes. td { vertical-align: top; }   img { vertical-align: middle; }", "baseline top middle bottom text-top text-bottom sub super" },
    { "visibility", "visibility: visible | hidden | collapse;   (hidden tiene il posto)\nes. .invisibile { visibility: hidden; }", "visible hidden collapse" },
    { "white-space", "white-space: normal | nowrap | pre | pre-wrap | pre-line;\nes. .codice { white-space: pre; }", "normal nowrap pre pre-wrap pre-line break-spaces" },
    { "width", "width: <misura>;\nes. width: 300px;   width: 50%;   width: calc(100% - 40px);", LARGO " calc()" },
    { "word-break", "word-break: normal | break-all | keep-all;\nes. .indirizzo { word-break: break-all; }", "normal break-all keep-all" },
    { "word-wrap", "word-wrap: normal | break-word;   (anche overflow-wrap)\nes. p { word-wrap: break-word; }", "normal break-word anywhere" },
    { "z-index", "z-index: <numero>;   chi sta sopra (con position)\nes. .finestra { position: fixed; z-index: 100; }", "auto 0 1 10 100" },
    { 0, 0, 0 }
};

static const char *const g_css_tutti = "inherit initial unset";

static const Voce *cerca(const Voce *t, const char *nome)
{
    for (; t->nome; t++)
        if (strcasecmp(t->nome, nome) == 0) return t;
    return 0;
}

const char *guida_tag(const char *nome, int *vuoto)
{
    const Voce *v = cerca(g_tag, nome);

    if (vuoto) *vuoto = v ? v->vuoto : 0;
    return v ? v->guida : 0;
}

const char *guida_attributo(const char *nome, int *booleano)
{
    const Voce *v = cerca(g_attributo, nome);

    if (booleano) *booleano = v ? v->vuoto : 0;
    return v ? v->guida : 0;
}

static const Css *css_di(const char *nome)
{
    const Css *c;

    for (c = g_css; c->nome; c++)
        if (strcasecmp(c->nome, nome) == 0) return c;
    return 0;
}

const char *guida_css(const char *proprieta)
{
    const Css *c = css_di(proprieta);

    return c ? c->guida : 0;
}

unsigned int css_proprieta_n(void)
{
    return (unsigned int)(sizeof(g_css) / sizeof(g_css[0])) - 1;
}

const char *css_proprieta(unsigned int i)
{
    return i < css_proprieta_n() ? g_css[i].nome : 0;
}

/* The keywords a property takes, space separated, then the three every
 * property takes; "" for an unknown property. */
const char *css_valori(const char *proprieta)
{
    const Css *c = css_di(proprieta);

    return c ? c->valori : "";
}

const char *css_valori_tutti(void) { return g_css_tutti; }
