#!/usr/bin/env python3
# tools/prove/eps_campione.py FILE.eps [W H R G B] - an EPS for the tests
# (voce 186): a bounding box of W x H points filled with one colour. GIMP
# renders it through Ghostscript at the resolution it loads at, so only the
# colour counts.
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import sys

f = sys.argv[1]
w, h, r, g, b = (int(x) for x in (sys.argv[2:7] or (40, 30, 30, 160, 60)))
open(f, "w").write(f"""%!PS-Adobe-3.0 EPSF-3.0
%%BoundingBox: 0 0 {w} {h}
%%EndComments
{r} 255 div {g} 255 div {b} 255 div setrgbcolor
-1 -1 {w + 2} {h + 2} rectfill
showpage
%%EOF
""")
