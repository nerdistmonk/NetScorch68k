#!/bin/bash
# Compile NSPR's Mac layer for 68020 and report per-file results.
# usage: TOOLCHAIN=<retro68 dir> compile-nspr.sh <prepared tree> <object dir>
set -u
TREE=$(cd "${1:?tree}" && pwd -P); OUT=${2:?object dir}; : "${TOOLCHAIN:?}"
. "$(dirname "$0")/flags.sh"
mkdir -p "$OUT"; ok=0; bad=0
cd "$TREE/nsprpub"
for f in pr/src/md/mac/*.c pr/src/{threads,io,memory,misc,malloc,linking}/*.c; do
	n=$(basename "$f" .c)
	# macsockclient.c needs the external "macsock" library, which isn't in the tree
	[ "$n" = macsockclient ] && continue
	extra=()
	case $f in pr/src/md/mac/*) extra=(-include "$HERE/shims/nsprmac.h");; esac
	if m68k-apple-macos-gcc -m68020 -O2 "${NS_DEFS[@]}" "${extra[@]}" "${NS_INC[@]}" -c "$f" -o "$OUT/$n.o" 2>"$OUT/$n.err"; then
		ok=$((ok+1))
	else
		bad=$((bad+1)); echo "FAIL $f: $(grep -m1 error "$OUT/$n.err")"
	fi
done
echo "ok=$ok failed=$bad"
