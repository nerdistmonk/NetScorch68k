# NetScorch68k

Work in progress: porting Mozilla classic (the June 1998 source drop) to 68k
Mac OS, cross-compiled on Linux with the Retro68 GCC toolchain.

This repo holds only our own work (patches, shims, build scripts, tests). It
does **not** contain the Mozilla source. You need the `mozilla-19980603`
Mac source archive, extracted (e.g. with `unar`), giving
`Mac Mozilla Source/mozilla`.

## Status

Compiled for 68020 with GCC 16 (Retro68), nothing beyond the JPEG test
has been linked or run yet:

| Library              | Result                                                    |
|----------------------|-----------------------------------------------------------|
| `jpeg`               | compiles; decodes a JPEG correctly on System 7 (Basilisk68k) |
| `nsprpub` (Mac layer)| 43 of 43 files compile (see below)                        |
| `js/ref`             | 23 of 24 compile; `js.c` is the shell and needs `JSFILE`  |

Known gaps:

- `macsockclient.c` is skipped: it needs the external "macsock" library, which
  is not in the tree. `macsockotpt.c` (Open Transport) compiles.
- `prmapopt.c`: Open Transport defines `TCP_NODELAY` as an enum, so the
  `#if defined(TCP_NODELAY)` check is disabled by the patch. Needs a proper fix.
- `shims/fcntl.h` uses guessed `O_*` values; check them before relying on file I/O.
- The three CodeWarrior inline-assembly blocks (Time Manager callback in
  `macthr.c`, StackSpace patch glue in `mdmac.c`) were rewritten for GCC and are
  untested at run time.
- The 68k-specific `_MD_GET_PC`/`_MD_GET_SP` macros had a typo (`->>`); fixed.

## Requirements

- Retro68 m68k toolchain (`m68k-apple-macos-gcc`) with Apple's Universal
  Interfaces installed (the CodeWarrior-era headers use Open Transport etc.).
- CMake, `patch`, `tr`.

## Build

```sh
# 1. LF-converted, patched working tree
scripts/prepare-tree.sh "/path/to/Mac Mozilla Source/mozilla" /tmp/ns-tree

# 2. compile checks
TOOLCHAIN=/path/to/retro68 scripts/compile-nspr.sh /tmp/ns-tree /tmp/ns-obj/nspr
TOOLCHAIN=/path/to/retro68 scripts/compile-js.sh   /tmp/ns-tree /tmp/ns-obj/js

# 3. JPEG test application
mkdir /tmp/ns-jpeg && cd /tmp/ns-jpeg
cmake /path/to/NetScorch68k/tests/jpeg -DTREE=/tmp/ns-tree \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/retro68/m68k-apple-macos/cmake/retro68.toolchain.cmake
make          # produces jpegtest.bin (MacBinary), jpegtest.APPL, jpegtest.dsk
```

The test prints the decoded size and three pixel values; they should read
`0,2,125 / 127,129,128 / 249,248,132`. It then idles with the console open;
quit it with Cmd-Option-Esc.

## How the tree is made to build

The source was written for CodeWarrior, so `scripts/flags.sh` fakes
`__option()` and `__declspec`, renames `dprintf` (clashes with POSIX) and uses
`-std=gnu89` (GCC 16 defaults to C23, where `bool` is a keyword). `shims/`
provides the few Metrowerks headers that don't exist in Retro68. The patch in
`patches/` fixes what shims cannot (see above).

## Licence

The Mozilla source is under the Netscape Public License 1.0, and the patch
modifies files from it. No licence has been chosen yet for the remaining
original files in this repo.
