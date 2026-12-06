#!/usr/bin/env python3
# =============================================================================
# tools/rust-exos/std/crate_exos.py - EX-OS in the crates that name systems
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     crate_exos.py target-lexicon <copy of the crate>
#     crate_exos.py cfg-expr       <copy of the crate>
#
# For ports built by cargo from vendored crates (tools/librsvg-exos): as
# exos_libc.py does for the crate libc, on COPIES, never on the vendor.
#
# ! target-lexicon parses target triples, and system-deps (every *-sys crate
# of GLib, cairo, pango) panics when a TARGET is not a builtin one and its
# triple does not parse: "Unrecognized operating system: exos". EX-OS gets
# its own OperatingSystem, a Unix one with the System V calling convention,
# beside Hurd - a POSIX system that is not Linux, like us.
# ! cfg-expr evaluates cfg(...) against that triple: exos joins the unix
# family, so a `cfg(unix)` dependency is taken as it is by rustc itself
# (target-family "unix" in x86_64-unknown-exos.json).
#
# Every change must find its text exactly once, else the script stops.
# =============================================================================
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from exos_libc import cambia  # noqa: E402


def target_lexicon(c):
    t = os.path.join(c, "src", "targets.rs")
    cambia(t, "    Hurd,\n", "    Hurd,\n    Exos,\n")
    cambia(t, '            Hurd => Cow::Borrowed("hurd"),\n',
           '            Hurd => Cow::Borrowed("hurd"),\n            Exos => Cow::Borrowed("exos"),\n')
    cambia(t, '            "hurd" => Hurd,\n', '            "hurd" => Hurd,\n            "exos" => Exos,\n')
    cambia(os.path.join(c, "src", "triple.rs"), "            | OperatingSystem::Hurd\n",
           "            | OperatingSystem::Hurd\n            | OperatingSystem::Exos\n")


def cfg_expr(c):
    cambia(os.path.join(c, "src", "expr.rs"), "                    | os::Hurd\n",
           "                    | os::Hurd\n                    | os::Exos\n")


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("target-lexicon", "cfg-expr"):
        sys.exit("uso: crate_exos.py target-lexicon|cfg-expr <cartella del crate>")
    {"target-lexicon": target_lexicon, "cfg-expr": cfg_expr}[sys.argv[1]](sys.argv[2])
    print(f"crate_exos: {sys.argv[1]} sa di EX-OS")
