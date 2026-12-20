#!/bin/sh
# Builds nethost, runs it over cases.txt against a private modsrv, and
# compares what it prints (less the timings) with expected.txt; runs
# csshost over csscases.txt and compares that with cssexpected.txt; and
# runs randhost, which checks the TLS random pool.
#   claude/hosttest/check.sh          check
#   claude/hosttest/check.sh -u       rewrite the expected files from this run
# BUILD (default /tmp/nethost-build) is the build directory. modsrv listens
# on PORT (default 8011); Python's http.server, which sends Last-Modified
# (modsrv doesn't, so netlib never uses the cache for its pages), on PORT+1;
# gophersrv on PORT+2 and ftpsrv on PORT+3.
set -e
H=$(cd "$(dirname "$0")" && pwd)
S=$(cd "$H/../.." && pwd)
BUILD=${BUILD:-/tmp/nethost-build}
PORT=${PORT:-8011}
T=$(mktemp -d)

PORT2=$((PORT + 1))
PORT3=$((PORT + 2))
PORT4=$((PORT + 3))
cmake -S "$H" -B "$BUILD" >/dev/null
if ! make -C "$BUILD" --no-print-directory >"$T/build.log" 2>&1; then
	cat "$T/build.log" >&2
	rm -rf "$T"
	exit 2
fi
# The build is warning-free; show any warning that turns up.
grep -i -A3 "warning:" "$T/build.log" >&2 || true

"$BUILD/csshost" "$H/csscases.txt" >"$T/cssgot" 2>&1 || echo "csshost exited $?" >>"$T/cssgot"
CSSFAIL=0
if [ "$1" = -u ]; then
	cp "$T/cssgot" "$H/cssexpected.txt"
elif diff -u "$H/cssexpected.txt" "$T/cssgot"; then
	echo "csshost: all $(grep -c ':' "$H/cssexpected.txt") lines as expected"
else
	CSSFAIL=1
fi

# randhost checks itself and prints one line, or each failure.
"$BUILD/randhost" || CSSFAIL=1

python3 "$S/claude/tools/modsrv.py" "$S/claude/testpages" "$PORT" 2>"$T/modsrv.log" &
SRV=$!
python3 -m http.server -b 127.0.0.1 -d "$S/claude/testpages" "$PORT2" 2>"$T/static.log" >&2 &
SRV2=$!
python3 "$S/claude/tools/gophersrv.py" "$PORT3" 2>"$T/gopher.log" >&2 &
SRV3=$!
python3 "$S/claude/tools/ftpsrv.py" "$PORT4" 2>"$T/ftp.log" >&2 &
SRV4=$!
trap 'kill $SRV $SRV2 $SRV3 $SRV4 2>/dev/null; rm -rf "$T"' EXIT
for p in $PORT $PORT2 $PORT3 $PORT4; do
	i=0
	until python3 -c "import socket; socket.create_connection(('127.0.0.1', $p), 1)" 2>/dev/null; do
		i=$((i + 1))
		[ $i -lt 50 ] || { echo "server on $p didn't start" >&2; exit 2; }
		sleep 0.1
	done
done

# cases.txt: one argument per line (URLs and nethost options); //@ or a line
# of just @ stands for 127.0.0.1:PORT (so ftp://user@{F} keeps its @), %% for
# 127.0.0.1:PORT2, {G} for PORT3, {F} for PORT4 and $TP for the test pages'
# directory.
sed -e '/^#/d' -e '/^$/d' -e "s|^@\$|127.0.0.1:$PORT|" -e "s|//@|//127.0.0.1:$PORT|g" \
	-e "s|%%|127.0.0.1:$PORT2|g" -e "s|{G}|127.0.0.1:$PORT3|g" -e "s|{F}|127.0.0.1:$PORT4|g" -e "s|\$TP|$S/claude/testpages|g" \
	"$H/cases.txt" >"$T/args"
set +e
(cd "$T" && tr '\n' '\0' <args | xargs -0 "$BUILD/nethost" -t 20) >"$T/out" 2>&1
set -e
sed -e 's/ secs=[0-9.]*$//' -e "s|127.0.0.1:$PORT2|%%|g" -e "s|127.0.0.1:$PORT3|{G}|g" -e "s|127.0.0.1:$PORT4|{F}|g" -e "s|127.0.0.1:$PORT|@|g" -e "s|$S/claude/testpages|\$TP|g" \
	"$T/out" >"$T/got"

if [ "$1" = -u ]; then
	cp "$T/got" "$H/expected.txt"
	echo "expected.txt and cssexpected.txt rewritten"
elif diff -u "$H/expected.txt" "$T/got"; then
	echo "nethost: all $(grep -c '^url=' "$T/got") loads as expected"
else
	exit 1
fi
exit $CSSFAIL
