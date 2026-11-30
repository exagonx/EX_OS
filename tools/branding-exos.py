#!/usr/bin/env python3
# =============================================================================
# tools/branding-exos.py - Exilla's and Exbird's own branding in the Gecko trees
#
#     python3 tools/branding-exos.py exilla   firefox-main
#     python3 tools/branding-exos.py exbird   thunderbird-main
#
# ! "Firefox" and "Thunderbird" are Mozilla's trademarks, and so are the
# development names ("Nightly", "Daily") and their logos: a build changed by
# us goes out under a name of its own (the user, 30 November 2026). The code
# stays MPL 2.0; only the name and the pictures change.
#
# Makes browser/branding/exilla (from browser/branding/unofficial) or
# comm/mail/branding/exbird (from comm/mail/branding/nightly): the base is
# copied whole (the Windows and macOS files stay, moz.build lists them), then
# the names in brand.ftl/.properties/.dtd and configure.sh, the PNG icons
# from tools/icone-cristallo.py, and the SVG logos (the icon inside an SVG;
# the wordmark as SVG text). The directory is a product: remade at every
# build by gecko-costruisci.sh and thunderbird-exos/costruisci.sh, never
# edited by hand, not in the patches (they are text, the icons are not).
# The mozconfigs choose it with --with-branding.
# =============================================================================
import base64
import io
import os
import re
import shutil
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import importlib.util

_spec = importlib.util.spec_from_file_location(
    "icone_cristallo", os.path.join(os.path.dirname(os.path.abspath(__file__)), "icone-cristallo.py"))
icone = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(icone)

PRODOTTI = {
    "exilla": dict(base="browser/branding/unofficial", dest="browser/branding/exilla",
                   nome="Exilla", disegno=icone.volpe, colore="#e8661c"),
    "exbird": dict(base="comm/mail/branding/nightly", dest="comm/mail/branding/exbird",
                   nome="Exbird", disegno=icone.passero, colore="#2f7fdc"),
}


def png_di(img, lato, tela=None):
    p = img.resize((lato, lato), Image.LANCZOS)
    if tela:
        t = Image.new("RGBA", tela, (0, 0, 0, 0))
        t.alpha_composite(p, ((tela[0] - lato) // 2, (tela[1] - lato) // 2))
        p = t
    return p


def svg_con(img, lato):
    b = io.BytesIO()
    png_di(img, lato).save(b, "PNG")
    d = base64.b64encode(b.getvalue()).decode("ascii")
    return ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
            'width="%d" height="%d" viewBox="0 0 %d %d">\n'
            '  <image width="%d" height="%d" xlink:href="data:image/png;base64,%s"/>\n</svg>\n'
            % (lato, lato, lato, lato, lato, lato, d))


def svg_scritta(nome, larg, alt, riempi):
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d">\n'
            '  <text x="0" y="%d" font-family="sans-serif" font-weight="bold" font-size="%d" '
            'fill="%s">%s</text>\n</svg>\n' % (larg, alt, larg, alt, int(alt * 0.8), int(alt * 0.82), riempi, nome))


def sostituisci(perc, regole):
    if not os.path.exists(perc):
        return
    s = open(perc, encoding="utf-8").read()
    for a, b in regole:
        s = re.sub(a, b, s, flags=re.M)
    open(perc, "w", encoding="utf-8").write(s)


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in PRODOTTI:
        print("uso: branding-exos.py exilla firefox-main | exbird thunderbird-main")
        return 2
    p = PRODOTTI[sys.argv[1]]
    albero = sys.argv[2]
    base, dest, nome = os.path.join(albero, p["base"]), os.path.join(albero, p["dest"]), p["nome"]
    if not os.path.isdir(base):
        print("branding-exos: manca", base)
        return 1
    shutil.rmtree(dest, ignore_errors=True)
    shutil.copytree(base, dest)
    img = p["disegno"]()

    for lato in (16, 22, 24, 32, 48, 64, 128, 256):
        f = os.path.join(dest, "default%d.png" % lato)
        png_di(img, lato).save(f)
    c = os.path.join(dest, "content")
    for f, lato, tela in (("about-logo.png", 192, None), ("about-logo@2x.png", 384, None),
                          ("about-logo-private.png", 192, None), ("about-logo-private@2x.png", 384, None),
                          ("about.png", 192, (300, 236))):
        if os.path.exists(os.path.join(c, f)):
            png_di(img, lato, tela).save(os.path.join(c, f))
    if os.path.exists(os.path.join(c, "about-background.png")):
        w, h = Image.open(os.path.join(c, "about-background.png")).size
        sf = Image.new("RGBA", (w, h))
        for y in range(h):
            t = y / max(1, h - 1)
            for x in range(w):
                sf.putpixel((x, y), (int(20 + 30 * t), int(40 + 60 * t), int(90 + 80 * t), 255))
        sf.save(os.path.join(c, "about-background.png"))
    for f in ("about-logo.svg", "logo-gradient.svg", "document_pdf.svg"):
        if os.path.exists(os.path.join(c, f)):
            open(os.path.join(c, f), "w").write(svg_con(img, 256))
    for f in ("about-wordmark.svg", "firefox-wordmark.svg"):
        if os.path.exists(os.path.join(c, f)):
            open(os.path.join(c, f), "w").write(svg_scritta(nome, 372, 99, "context-fill"))
    if os.path.exists(os.path.join(dest, "TB-symbolic.svg")):
        open(os.path.join(dest, "TB-symbolic.svg"), "w").write(svg_con(img, 32))

    nomi = [
        (r"^(-brand-shorter-name|-brand-short-name|-brand-shortcut-name|-brand-full-name|-brand-product-name) = .*$",
         r"\1 = " + nome),
        (r"^(brandShorterName|brandShortName|brandFullName|brandProductName)=.*$", r"\1=" + nome),
        (r'^(<!ENTITY\s+(brandShortName|brandShorterName|brandFullName|brandProductName)\s+)"[^"]*">',
         r'\1"' + nome + '">'),
    ]
    loc = os.path.join(dest, "locales", "en-US")
    for f in ("brand.ftl", "brand.properties", "brand.dtd"):
        sostituisci(os.path.join(loc, f), nomi)
    sostituisci(os.path.join(dest, "configure.sh"),
                [(r"^MOZ_APP_DISPLAYNAME=.*$", 'MOZ_APP_DISPLAYNAME="%s"' % nome),
                 (r"^MOZ_MACBUNDLE_ID=.*$", 'MOZ_MACBUNDLE_ID="%s"' % nome.lower())])
    print("branding-exos: %s in %s" % (nome, dest))
    return 0


if __name__ == "__main__":
    sys.exit(main())
