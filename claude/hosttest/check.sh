#!/bin/sh
# Builds nethost, runs it over cases.txt against a private modsrv, and
# compares what it prints (less the timings) with expected.txt; runs
# csshost over csscases.txt and compares that with cssexpected.txt; and
# runs randhost, which checks the TLS random pool, and charhost, which
# checks the conversion of page text to Mac Roman; and runs pnghost over
# png/ (also scaled), gifhost over gif/ and parsehost over parse/ and compares
# those with pngexpected.txt, gifexpected.txt and parseexpected.txt.
#   claude/hosttest/check.sh          check
#   claude/hosttest/check.sh -u       rewrite the expected files from this run
# BUILD (default /tmp/nethost-build) is the build directory. modsrv listens
# on PORT (default 8011); Python's http.server, which sends Last-Modified
# (modsrv doesn't, so netlib never uses the cache for its pages), on PORT+1;
# gophersrv on PORT+2 and ftpsrv on PORT+3; hotlinesrv on PORT+10 to PORT+13 (its trackers on 5498, TLS on 5600 and 5601); modsrv's TLS listeners on
# PORT+4 to PORT+7 and gophers on PORT+8 and PORT+9, with certificates mkcerts.sh makes for the run.
set -e
H=$(cd "$(dirname "$0")" && pwd)
S=$(cd "$H/../.." && pwd)
BUILD=${BUILD:-/tmp/nethost-build}
PORT=${PORT:-8011}
T=$(mktemp -d)

PORT2=$((PORT + 1))
PORT3=$((PORT + 2))
PORT4=$((PORT + 3))
TLS1=$((PORT + 4))
TLS2=$((PORT + 5))
TLS3=$((PORT + 6))
TLS4=$((PORT + 7))
GTLS1=$((PORT + 8))
GTLS2=$((PORT + 9))
HLPORT=$((PORT + 10))
# ...its transfers on HLPORT+1, then the members-only one and its transfers.
HMPORT=$((HLPORT + 2))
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

# randhost and charhost check themselves; each prints one line, or each failure.
"$BUILD/randhost" || CSSFAIL=1
"$BUILD/charhost" || CSSFAIL=1
(cd "$T" && "$BUILD/markshost") || CSSFAIL=1

(cd "$H/png" && "$BUILD/pnghost" pngsuite/*.png crashers/*.png) >"$T/pnggot" 2>&1 ||
	echo "pnghost exited $?" >>"$T/pnggot"
# Shown smaller and larger (ipng.c then keeps only the sampled pixels of an
# interlaced image): each interlaced basi* must come out as its basn* twin.
for s in 13x9 50x40; do
	for k in i n; do
		(cd "$H/png/pngsuite" && "$BUILD/pnghost" -s $s bas$k*.png) 2>&1 |
			sed "s/^bas$k/$s bas?/" >"$T/png$k"
	done
	cat "$T/pngn" >>"$T/pnggot"
	cmp -s "$T/pngi" "$T/pngn" ||
		echo "pnghost -s $s: interlaced and plain differ" >>"$T/pnggot"
done
if [ "$1" = -u ]; then
	cp "$T/pnggot" "$H/pngexpected.txt"
elif diff -u "$H/pngexpected.txt" "$T/pnggot"; then
	echo "pnghost: all $(grep -c ':' "$H/pngexpected.txt") images as expected"
else
	CSSFAIL=1
fi

(cd "$H/gif" && "$BUILD/gifhost" *.gif) >"$T/gifgot" 2>&1 ||
	echo "gifhost exited $?" >>"$T/gifgot"
if [ "$1" = -u ]; then
	cp "$T/gifgot" "$H/gifexpected.txt"
elif diff -u "$H/gifexpected.txt" "$T/gifgot"; then
	echo "gifhost: all $(grep -c ':' "$H/gifexpected.txt") images as expected"
else
	CSSFAIL=1
fi

# A small stack, as on the Mac: the parser mustn't nest once per error.
(cd "$H/parse" && ulimit -s 256 && "$BUILD/parsehost" *.html) >"$T/parsegot" 2>&1 ||
	echo "parsehost exited $?" >>"$T/parsegot"
if [ "$1" = -u ]; then
	cp "$T/parsegot" "$H/parseexpected.txt"
elif diff -u "$H/parseexpected.txt" "$T/parsegot"; then
	echo "parsehost: all $(grep -c ':' "$H/parseexpected.txt") pages as expected"
else
	CSSFAIL=1
fi

sh "$H/mkcerts.sh" "$T/certs"
C=$T/certs
python3 "$S/claude/tools/modsrv.py" "$S/claude/testpages" "$PORT" "$TLS1:$C/rsa.pem" \
	"$TLS2:$C/ec.pem" "$TLS3:$C/wrong.pem" "$TLS4:$C/self.pem" 2>"$T/modsrv.log" &
SRV=$!
python3 -m http.server -b 127.0.0.1 -d "$S/claude/testpages" "$PORT2" 2>"$T/static.log" >&2 &
SRV2=$!
python3 "$S/claude/tools/gophersrv.py" "$PORT3" 2>"$T/gopher.log" >&2 &
SRV3=$!
python3 "$S/claude/tools/ftpsrv.py" "$PORT4" 2>"$T/ftp.log" >&2 &
SRV4=$!
python3 "$S/claude/tools/gophersrv.py" "$GTLS1" "$S/claude/testpages" localhost "$C/rsa.pem" \
	2>"$T/gophers.log" >&2 &
SRV5=$!
python3 "$S/claude/tools/gophersrv.py" "$GTLS2" "$S/claude/testpages" localhost "$C/self.pem" \
	2>"$T/gophers2.log" >&2 &
SRV6=$!
python3 "$S/claude/tools/hotlinesrv.py" "$HLPORT" "$C/rsa.pem" 2>"$T/hotline.log" >&2 &
SRV7=$!
trap 'kill $SRV $SRV2 $SRV3 $SRV4 $SRV5 $SRV6 $SRV7 2>/dev/null; rm -rf "$T"' EXIT
for p in $PORT $PORT2 $PORT3 $PORT4 $TLS1 $TLS2 $TLS3 $TLS4 $GTLS1 $GTLS2 $HLPORT $HMPORT 5498; do
	i=0
	until python3 -c "import socket; socket.create_connection(('127.0.0.1', $p), 1)" 2>/dev/null; do
		i=$((i + 1))
		[ $i -lt 50 ] || { echo "server on $p didn't start" >&2; exit 2; }
		sleep 0.1
	done
done

# cases.txt: one argument per line (URLs and nethost options); //@ or a line
# of just @ stands for 127.0.0.1:PORT (so ftp://user@{F} keeps its @), %% for
# 127.0.0.1:PORT2, {G} for PORT3, {F} for PORT4, {S1} to {S4} for
# localhost:PORT+4 to PORT+7, {T1} and {T2} for the gophers servers on
# PORT+8 (good certificate) and PORT+9 (self-signed), {H} for localhost:PORT (plain http on the
# https servers' name, for cookies) and $TP for the test pages' directory.
sed -e '/^#/d' -e '/^$/d' -e "s|^@\$|127.0.0.1:$PORT|" -e "s|//@|//127.0.0.1:$PORT|g" \
	-e "s|{S1}|localhost:$TLS1|g" -e "s|{S2}|localhost:$TLS2|g" -e "s|{S3}|localhost:$TLS3|g" -e "s|{S4}|localhost:$TLS4|g" \
	-e "s|{T1}|localhost:$GTLS1|g" -e "s|{T2}|localhost:$GTLS2|g" \
	-e "s|{H}|localhost:$PORT|g" -e "s|%%|127.0.0.1:$PORT2|g" -e "s|{G}|127.0.0.1:$PORT3|g" -e "s|{HL}|127.0.0.1:$HLPORT|g" -e "s|{HM}|127.0.0.1:$HMPORT|g" -e "s|{F}|127.0.0.1:$PORT4|g" -e "s|\$TP|$S/claude/testpages|g" \
	"$H/cases.txt" >"$T/args"
set +e
(cd "$T" && tr '\n' '\0' <args | xargs -0 "$BUILD/nethost" -t 20) >"$T/out" 2>&1
# Trusted-certificate files (-a, as the Mac's Trusted Certificates folder),
# each in a run of its own: the CA as PEM with Mac (CR) line ends; a server's
# own certificates, trusted for themselves only (the other server and the
# wrong name still get the error page); a PEM file whose private key is
# skipped; and a file with no certificate.
tr '\n' '\r' <"$C/ca.crt" >"$C/ca-cr.crt"
(cd "$T" && "$BUILD/nethost" -t 20 -c ta1 -a certs/ca-cr.crt "https://localhost:$TLS2/long.html"
	"$BUILD/nethost" -t 20 -c ta2 -a certs/rsa.crt -a certs/wrong.crt "https://localhost:$TLS1/long.html" \
		"https://localhost:$TLS2/long.html" "https://localhost:$TLS3/long.html"
	"$BUILD/nethost" -t 20 -c ta3 -a certs/rsa.pem "https://localhost:$TLS2/long.html"
	"$BUILD/nethost" -t 20 -c ta4 -a certs/rsa.key "https://localhost:$TLS1/long.html") >>"$T/out" 2>&1
set -e
sed -e 's/ secs=-\{0,1\}[0-9.]*$//' -e "s|localhost:$TLS1|{S1}|g" -e "s|localhost:$TLS2|{S2}|g" -e "s|localhost:$TLS3|{S3}|g" -e "s|localhost:$TLS4|{S4}|g" -e "s|localhost:$GTLS1|{T1}|g" -e "s|localhost:$GTLS2|{T2}|g" -e "s|localhost:$PORT|{H}|g" -e "s|127.0.0.1:$PORT2|%%|g" -e "s|127.0.0.1:$PORT3|{G}|g" -e "s|127.0.0.1:$PORT4|{F}|g" -e "s|127.0.0.1:$HLPORT|{HL}|g" -e "s|127.0.0.1:$HMPORT|{HM}|g" -e "s|127.0.0.1:$PORT|@|g" -e "s|$S/claude/testpages|\$TP|g" \
	"$T/out" >"$T/got"

if [ "$1" = -u ]; then
	cp "$T/got" "$H/expected.txt"
	echo "expected.txt, cssexpected.txt, pngexpected.txt, gifexpected.txt and parseexpected.txt rewritten"
elif diff -u "$H/expected.txt" "$T/got"; then
	echo "nethost: all $(grep -c '^url=' "$T/got") loads as expected"
else
	exit 1
fi
exit $CSSFAIL
