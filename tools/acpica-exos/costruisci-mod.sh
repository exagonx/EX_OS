#!/bin/sh
# tools/acpica-exos/costruisci-mod.sh - /dev/acpi.mod, ACPICA in a kernel module
# (voce 149, kernel 0.381). Called by the Makefile:
#
#     sh tools/acpica-exos/costruisci-mod.sh i386|x86_64 CARTELLA MODULO VERSIONE
#
# CARTELLA holds the objects, MODULO is the .mod written, VERSIONE the kernel's
# (tools/modulo-coda.py: the module is good only for that kernel).
#
# acpica/ is the clone of open-acpica/acpica on the branch exos-20260930 (the
# 20260930 release, verified as tools/sorgenti-terzi.txt says). Missing: it is
# cloned at the tag and exos-20260930.patch applied (acenv.h picks
# kernel/moduli/acpi/acexos.h with -D_EXOS) - from a GitHub clone everything
# is fetched and built.
#
# ! ONLY THE INTERPRETER'S COMPONENTS: no debugger, no disassembler, no
# rsdump.c (resource dumps exist for the debugger only). No C library either:
# ACPICA's own utclib.c and utprint.c give memcpy, vsnprintf and company.
set -e
ARCH=$1; DIR=$2; OUT=$3; VER=$4
[ -n "$VER" ] || { echo "uso: $0 i386|x86_64 CARTELLA MODULO VERSIONE"; exit 1; }
VERSIONE_ACPICA=20260930

if [ ! -d acpica/source/components ]; then
    echo "[..] acpica/ manca: lo clono (open-acpica/acpica, $VERSIONE_ACPICA)"
    git clone -q --branch "$VERSIONE_ACPICA" https://github.com/open-acpica/acpica.git acpica
    git -C acpica switch -q -c "exos-$VERSIONE_ACPICA"
fi
if ! grep -q '_EXOS' acpica/source/include/platform/acenv.h; then
    echo "[..] acpica/: applico tools/acpica-exos/exos-$VERSIONE_ACPICA.patch"
    git -C acpica apply "$(pwd)/tools/acpica-exos/exos-$VERSIONE_ACPICA.patch"
fi

if [ "$ARCH" = x86_64 ]; then
    M="-m64 -mno-red-zone -mgeneral-regs-only -mcmodel=small"; EMU=elf_x86_64
else
    M="-m32 -march=pentium-mmx -mtune=pentium-mmx"; EMU=elf_i386
fi
# at 64 bit each segment on its own pages, with rights of its own (0.402)
SEPARA="-z noseparate-code -z max-page-size=16"
[ "$ARCH" = x86_64 ] && SEPARA="-z separate-code -z max-page-size=4096"
COMUNI="-ffreestanding -fno-builtin -fno-stack-protector -fPIC -fvisibility=hidden \
 -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -O2"
ACPICA_FL="$M $COMUNI -std=gnu11 -D_EXOS -I kernel/moduli/acpi -I acpica/source/include"

rm -rf "$DIR"; mkdir -p "$DIR"
# ACPICA's own files without warnings (its code, not ours: -w), in parallel
ls acpica/source/components/dispatcher/*.c acpica/source/components/events/*.c \
   acpica/source/components/executer/*.c acpica/source/components/hardware/*.c \
   acpica/source/components/namespace/*.c acpica/source/components/parser/*.c \
   acpica/source/components/resources/*.c acpica/source/components/tables/*.c \
   acpica/source/components/utilities/*.c | grep -v '/rsdump\.c$' > "$DIR/elenco"
N=$(nproc 2>/dev/null || echo 2)
# ! NOT A LETTER AS xargs's PLACEHOLDER: with "F" a folder with a capital F in
# its path got the file's name in the middle of it.
xargs -P "$N" -I '{}' sh -c 'gcc '"$ACPICA_FL"' -w -c "$1" -o "$2/$(basename "$1" .c).o"' sh '{}' "$DIR" < "$DIR/elenco"
[ "$(ls "$DIR"/*.o | wc -l)" -eq "$(wc -l < "$DIR/elenco")" ] || { echo "acpi.mod: un file di ACPICA non compila"; exit 1; }
gcc $ACPICA_FL -Wall -Wextra -Wno-unused-parameter -c kernel/moduli/acpi/osexos.c -o "$DIR/osexos.o"
gcc $M $COMUNI -std=c11 -Wall -Wextra -I kernel/include -I lib/include \
    -c kernel/moduli/acpi/ingresso.c -o "$DIR/ingresso.o"
ld -m $EMU -shared -Bsymbolic --no-undefined -z text -z norelro $SEPARA \
   -z noexecstack --hash-style=sysv --build-id=none -s \
   -e modulo_ingresso -nostdlib "$DIR"/*.o -o "$DIR/acpi.so"
strip -R .comment "$DIR/acpi.so"
python3 tools/modulo-coda.py "$DIR/acpi.so" "$OUT" "$VER" "$ARCH"
