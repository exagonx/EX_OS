# Cursori Cristallo per EX-OS / ExWin

Quattro cursori 32×32 in pixel art con canale alfa, più un modulo C già pronto
(senza libc) che li disegna su framebuffer a 32, 24 o 16 bpp con hotspot,
fusione alfa e animazione.

![anteprima](anteprima.png)

## Contenuto

| Percorso | Cosa contiene |
|---|---|
| `png/` | i 10 PNG RGBA 32×32 + `load_strip.png` (i 7 fotogrammi in fila, 224×32) |
| `include/ex_cursor.h` | API, tipi, enum delle forme e dei formati di framebuffer |
| `src/ex_cursor.c` | cursore software: save-under, composizione, fusione alfa, animazione |
| `src/ex_cursor_data.c` | pixel dei cursori in C (generato dai PNG) |
| `tools/gen_cursors.py` | i disegni in ASCII art: rigenera i PNG |
| `tools/png2c.py` | converte i PNG in `ex_cursor_data.c` (hotspot e durate sono qui) |
| `test/anteprima_host.c` | test su Linux: verifica e produce anteprime `.ppm` |
| `Makefile` | `make test` (test su host), `make dati` (rigenera PNG e C) |

## Specifiche dei cursori

| Forma (enum) | File | Hotspot (x,y) | Fotogrammi | Equivalente Windows |
|---|---|---|---|---|
| `EX_CUR_ARROW` puntatore | `arrow.png` | 0,0 | 1 | IDC_ARROW |
| `EX_CUR_TEXT` testo (I-beam) | `ibeam.png` | 15,15 | 1 | IDC_IBEAM |
| `EX_CUR_BUSY` sistema carico | `busy.png` | 0,0 | 1 | IDC_APPSTARTING |
| `EX_CUR_WAIT` caricamento | `load_*.png` | 16,16 | 7 | IDC_WAIT |

L'**hotspot** è il pixel che "punta": il cursore si disegna con l'angolo in alto
a sinistra in `(mouse_x - hot_x, mouse_y - hot_y)`.

**Animazione di `EX_CUR_WAIT`** (ciclo di 1870 ms, poi ricomincia):

| # | File | Durata | Contenuto |
|---|---|---|---|
| 0 | `load_f0.png` | 400 ms | sabbia tutta sopra |
| 1 | `load_f1.png` | 400 ms | la sabbia scende |
| 2 | `load_f2.png` | 400 ms | quasi vuota sopra |
| 3 | `load_f3.png` | 400 ms | sabbia tutta sotto |
| 4 | `load_r45.png` | 90 ms | rotazione 45° |
| 5 | `load_r90.png` | 90 ms | rotazione 90° |
| 6 | `load_r135.png` | 90 ms | rotazione 135° |

La clessidra è simmetrica rispetto al centro: a 180° coincide con `f0`, per
questo il ciclo si chiude senza scatti.

## Formato dei pixel e palette

- 32×32, righe dall'alto verso il basso, `uint32_t` = `0xAARRGGBB`.
- Alfa **non premoltiplicato**: `out = src·a + dst·(255−a)`, diviso 255.
- Ombra generata in automatico: nero alfa 72 a (+1,+1) e alfa 30 a (+2,+2).

| Lettera | Uso | RGB | Alfa |
|---|---|---|---|
| K | contorno | `#0C2638` | 255 |
| W | riflesso | `#FFFFFF` | 245 |
| L | cristallo chiaro | `#D6F5FF` | 225 |
| C | cristallo medio | `#80D0F0` | 215 |
| D | cristallo profondo | `#2692C6` | 228 |
| E | vetro vuoto della clessidra | `#C8EEFF` | 85 |
| Y / G / H | sabbia luce / media / ombra | `#FFECA0` / `#F4C046` / `#CC8A1E` | 255 |

## Integrazione in ExWin

Aggiungi `include/ex_cursor.h`, `src/ex_cursor.c` e `src/ex_cursor_data.c` al
Makefile di ExWin (o del driver video). Compilano con `-std=c99 -ffreestanding`,
anche `-m32`, e non chiamano nessuna funzione esterna.

Formati di framebuffer supportati (`ex_fb_t.fmt`):

- `EX_FB_XRGB8888`: 32 bpp, byte in memoria B,G,R,X. È il caso normale VBE e GOP "BGR".
- `EX_FB_XBGR8888`: 32 bpp, byte R,G,B,X (GOP `PixelRedGreenBlueReserved8BitPerColor`).
- `EX_FB_RGB888`: 24 bpp VBE.
- `EX_FB_RGB565`: 16 bpp.

### Modo A: disegni direttamente nel framebuffer

Il modulo salva i pixel sotto il cursore e li rimette quando lo sposta.
Nell'esempio, `vbe_*`, `ticks_ms()`, `hit_test_cursor()` e `window_paint()`
stanno per le tue funzioni.

```c
#include "ex_cursor.h"

static ex_fb_t fb;

void wm_init(void)
{
    fb.base   = (uint8_t *)vbe_lfb;      /* framebuffer lineare */
    fb.pitch  = vbe_pitch;               /* byte per riga, NON width*4 */
    fb.width  = vbe_width;
    fb.height = vbe_height;
    fb.fmt    = EX_FB_XRGB8888;

    ex_cursor_init(&fb, ticks_ms());
    desktop_draw();
    ex_cursor_move(fb.width / 2, fb.height / 2);
    ex_cursor_show();                    /* parte nascosto: ora compare */
}

void wm_on_mouse(int x, int y)           /* a ogni pacchetto del mouse */
{
    ex_cursor_move(x, y);
    ex_cursor_set(hit_test_cursor(x, y), ticks_ms());
}

void wm_idle(void)                       /* ogni 10-20 ms */
{
    ex_cursor_tick(ticks_ms());          /* anima la clessidra */
}

void wm_paint(window_t *w)               /* qualunque disegno a schermo */
{
    ex_cursor_hide();
    window_paint(w);
    ex_cursor_show();
}
```

**Regola d'oro:** prima di disegnare dove c'è il cursore chiama `ex_cursor_hide()`,
dopo chiama `ex_cursor_show()`. Le chiamate si possono annidare. Se no, il
cursore lascia una "scia" o rimette sullo schermo pixel vecchi. Per non
nasconderlo a ogni disegno, controlla prima se il rettangolo da ridisegnare
interseca quello di `ex_cursor_rect()`.

### Modo B: ExWin ha un back buffer (compositor)

Non serve salvare nulla: disegni il cursore per ultimo in ogni frame.

```c
void compositor_frame(void)
{
    compose_windows(&backbuf);
    uint16_t f = ex_cursor_frame_at(shape, shape_since_ms, ticks_ms());
    ex_cursor_compose(&backbuf, mouse_x, mouse_y, shape, f);
    copy_dirty(&backbuf, &fb);   /* includi il rettangolo vecchio e quello nuovo */
}
```

Il modo B è preferibile anche su hardware vecchio (Pentium, schede PCI/AGP):
leggere dalla memoria video è molto lento. Il modo A legge 32×32 pixel dalla VRAM
a ogni movimento, quindi se hai già una copia dello schermo in RAM, componi da lì.

## Quando mostrare ogni cursore (proposta)

Priorità, dalla più alta: `WAIT` sopra la finestra che carica, poi `BUSY`, poi `TEXT`, poi `ARROW`.

- **ARROW**: è il cursore predefinito.
- **TEXT**: quando il mouse è sopra un'area di testo (editor di ExIDE, campi di
  input, terminale). Conviene che ogni finestra registri presso il WM dei
  rettangoli con la loro forma, ad esempio `win_set_cursor_region(win, rect, EX_CUR_TEXT)`.
  Così l'hit-test avviene nel WM senza un giro di IPC a ogni movimento del mouse.
- **BUSY** (sistema carico, ma accetta ancora i clic):
  - dal `SYS_SPAWN` di un programma grafico finché non mappa la prima finestra, con un massimo di circa 5 s;
  - oppure quando la media dei processi pronti nella run queue supera una soglia
    (per esempio 2 per CPU), calcolata dal kernel ed esposta al WM via IPC.
- **WAIT** (il programma sta caricando): solo sopra le finestre di un processo che
  lo chiede esplicitamente con un messaggio IPC al WM (`CURSOR_WAIT on/off`), o che
  non risponde a un messaggio di ping entro circa 2 s. Fuori da quella finestra
  si torna alla forma normale.

## Animazione e tempo

`ex_cursor_tick(now_ms)` vuole millisecondi monotoni, anche a bassa risoluzione:
un PIT a 100 Hz, con tick da 10 ms, va bene perché il fotogramma più breve dura
90 ms. Il contatore può fare il giro a 32 bit senza problemi. La funzione
ridisegna solo quando cambia fotogramma.

## Memoria

- Dati dei cursori: 10 fotogrammi × 4 KiB = 40 KiB in `.rodata`.
- Buffer di save-under: `EX_CURSOR_MAX² × 4` byte, cioè 16 KiB con 64. Con
  cursori solo da 32×32 puoi mettere `EX_CURSOR_MAX 32` in `ex_cursor.h` e scende a 4 KiB.

## Casi particolari

- **Modi a 8 bpp / 4 bpp (palette VGA):** non c'è fusione alfa. Disegna i pixel
  con alfa ≥ 128 usando il colore della palette più vicino e salta gli altri.
  L'ombra sparisce, ma il cursore resta leggibile grazie al contorno K.
- **Cursore hardware (porting a 64 bit, QEMU con virtio-gpu):** virtio-gpu ha un
  piano cursore ARGB 64×64. Copia il PNG 32×32 in un'immagine 64×64 trasparente,
  passa `hot_x`/`hot_y` nel comando di aggiornamento del cursore e muovilo con il
  comando di spostamento. Sulle schede vere senza driver nativo resta il cursore
  software.

## Modificare o rigenerare

```sh
make dati          # = python3 tools/gen_cursors.py png
                   #   python3 tools/png2c.py png src/ex_cursor_data.c
```

- Per cambiare il disegno: modifica le tabelle ASCII in `tools/gen_cursors.py`
  (una lettera per colore, `.` trasparente).
- Per ritoccare a mano i PNG (GIMP ecc.): tienili RGBA, poi lancia solo `png2c.py`.
- Hotspot e durate dei fotogrammi si cambiano nella tabella `CURSORS` di `tools/png2c.py`.

Servono Python 3 e Pillow (`apt install python3-pil`).

## Test su Linux

```sh
make test
```

Verifica che la fusione alfa sia esatta su tutti i 16,7 milioni di casi di un
canale. Controlla anche che `hide()` rimetta lo sfondo identico, compresi i bordi
dello schermo e l'animazione, in tutti e tre i formati. Infine scrive
`anteprima_xrgb.ppm`, `anteprima_565.ppm` e `anteprima_888.ppm`.
