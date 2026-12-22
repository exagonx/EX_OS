'' =============================================================================
'' tools/prove/multiterm.bas - FreeBASIC's MULTIKEY in the ExWin Terminale (D54)
'' Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
'' SPDX-License-Identifier: GPL-2.0-or-later
''
'' Run inside the Terminale by tools/prova_multikey.sh: the keys held down
'' come from the window server through libexwin.so. QEMU holds a for 1.5 s,
'' then the up arrow (0xE0 0x48: SC_UP) for 1.5 s. The lines go to the file
'' named on the command line (the Terminale's screen is not on the serial):
'' "MK BENE ..." or "MK MALE ...", last "MK FINE TUTTO" or "MK FINE MALE n".
'' =============================================================================

dim shared as integer male, f

sub dice(byval ok as integer, byref cosa as string)
	print #f, iif(ok, "MK BENE ", "MK MALE "); cosa
	if ok = 0 then male += 1
end sub

dim as double t0
dim as integer visto

f = freefile
open command(1) for output as #f
print "MK PRONTO"
print #f, "MK PRONTO"

'' the Enter that started us may still be down: wait for it to go up
t0 = timer
do: sleep 10, 1: loop while multikey(&h1C) andalso timer - t0 < 3

t0 = timer
visto = 0
do
	if multikey(&h1E) then visto = 1: exit do
	sleep 10, 1
loop while timer - t0 < 20
dice(visto, "multikey(A) premuto")
t0 = timer
do: sleep 10, 1: loop while multikey(&h1E) andalso timer - t0 < 10
dice(multikey(&h1E) = 0, "multikey(A) lasciato")

t0 = timer
visto = 0
do
	if multikey(&h48) then visto = 1: exit do
	sleep 10, 1
loop while timer - t0 < 20
dice(visto, "multikey(SC_UP) premuto")
while inkey <> "": wend

print #f, "MK FINE "; iif(male = 0, "TUTTO", "MALE " & male)
close #f
end male
