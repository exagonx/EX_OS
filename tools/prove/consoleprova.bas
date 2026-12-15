'' =============================================================================
'' tools/prove/consoleprova.bas - FreeBASIC's console on EX-OS (voce 173)
''
'' Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
'' SPDX-License-Identifier: GPL-2.0-or-later
''
'' The functions that did not link until voce 173 ("undefined reference to
'' fb_ConsoleKeyHit, fb_ConsoleInkey, fb_ConsoleGetkey"): CLS, COLOR, LOCATE,
'' CSRLIN, POS, WIDTH, INKEY, GETKEY, MULTIKEY, TIMER, SLEEP, DIR, the date.
'' Each check prints "FB BENE ..." or "FB MALE ..."; the keys come from
'' tools/prova_freebasic.sh through QEMU's monitor: x when "FB PREMI X" shows,
'' then a held for 1.5 s when "FB TIENI A" shows. Outside EX-OS it runs as well
'' (on a Linux console, or in a terminal: MULTIKEY by X11 there).
'' =============================================================================

dim shared as integer male

sub dice(byval ok as integer, byref cosa as string)
	if ok then
		print "FB BENE "; cosa
	else
		print "FB MALE "; cosa
		male += 1
	end if
end sub

dim as string k
dim as long g, w
dim as double t0
dim as integer r, c, visto

cls
print "FB INIZIO"
dice(csrlin = 2, "cls e una riga: csrlin " & csrlin)

locate 6, 11
color 14, 1
print "giallo su blu";
color 7, 0
dice(csrlin = 6 andalso pos = 24, "locate 6,11 e 13 lettere: " & csrlin & "," & pos)
print

w = width()
dice(loword(w) >= 40 andalso hiword(w) >= 20, "width " & loword(w) & "x" & hiword(w))

t0 = timer
sleep 300, 1
dice(timer - t0 >= 0.25 andalso timer - t0 < 2, "sleep 300 e timer: " & int((timer - t0) * 1000) & " ms")
dice(len(date) = 10 andalso len(time) = 8, "date " & date & " time " & time)

k = inkey
dice(k = "", "inkey senza tasti: len " & len(k))

print "FB PREMI X"
g = getkey
dice(g = asc("x"), "getkey " & g)

print "FB TIENI A"
t0 = timer
visto = 0
do
	if multikey(&h1E) then visto = 1: exit do
	sleep 10, 1
loop while timer - t0 < 15
dice(visto, "multikey(A) premuto")
t0 = timer
do
	sleep 10, 1
loop while multikey(&h1E) andalso timer - t0 < 10
dice(multikey(&h1E) = 0, "multikey(A) lasciato")
while inkey <> "": wend

dice(len(dir(command(0))) > 0, "dir del programma: " & dir(command(0)))

print "FB FINE "; iif(male = 0, "TUTTO", "MALE " & male)
end male
