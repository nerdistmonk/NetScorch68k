#!/bin/bash
# Build an LF, GCC-ready working tree from the Mac Mozilla source (June 1998).
#
# usage: prepare-tree.sh <path to "Mac Mozilla Source/mozilla"> <output dir> [--no-patch]
#
# The original files are CR-terminated MacRoman; only .c/.h/.cpp/.cp/.def files from
# the directories we use are copied, with CR converted to LF (bytes are
# otherwise untouched).
set -e
SRC=${1:?usage: $0 <mozilla source dir> <output dir> [--no-patch]}
OUT=${2:?usage: $0 <mozilla source dir> <output dir> [--no-patch]}
HERE=$(cd "$(dirname "$0")/.." && pwd -P)

conv() { # conv <src subdir> <dest subdir>
	local s="$SRC/$1" d="$OUT/$2" f
	( cd "$s" && find . -type f \( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.cp' -o -name '*.def' -o -name '*.i' -o -name '*.rmap' \) -not -path '*CVS*' ) |
	while read -r f; do
		mkdir -p "$d/$(dirname "$f")"
		tr '\r' '\n' < "$s/$f" > "$d/$f"
	done
}

mkdir -p "$OUT"
conv jpeg jpeg
conv js js
conv include include
conv nsprpub nsprpub
conv sun-java/stubs sun-java/stubs
conv lib/mac/NSStdLib/include nsstd
# client layers (layout, parser, style, network, ...) for tests/layout
for d in lib network modules dbm cmd/stubfe cmd/macfe/include cmd/macfe/utility; do conv $d $d; done
conv lib/mac/MacMemoryAllocator/include nsprpub/lib/macmem

if [ "$3" != "--no-patch" ]; then
	for p in "$HERE"/patches/*.patch; do
		patch -d "$OUT" -p1 < "$p"
	done
fi
echo "tree ready: $OUT"
