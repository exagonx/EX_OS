# tools/quanti-insieme.sh - sourced by the builds that start many compilers
# (voce 197): INSIEME is how many at once, the number make was given.
#
#     make iso64        one at a time, as always
#     make -j4 iso64    four
#     EXOS_INSIEME=4 tools/costruisci-utente64.sh    without make
#
# ! make hands -jN down in MAKEFLAGS and nothing else tells: `make -j` with no
# number means "no limit", and here it is the processors there are.
INSIEME=${EXOS_INSIEME:-}
if [ -z "$INSIEME" ]; then
    case " ${MAKEFLAGS:-} " in
    *" -j"[0-9]*) INSIEME=$(printf '%s\n' " $MAKEFLAGS " | sed 's/.* -j\([0-9][0-9]*\).*/\1/') ;;
    *" -j "*)     INSIEME=$(nproc 2>/dev/null || echo 1) ;;
    esac
fi
case "$INSIEME" in ''|0|*[!0-9]*) INSIEME=1 ;; esac
