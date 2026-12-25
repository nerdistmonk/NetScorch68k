# NetScorch68k Developer's Handbook

For a developer who is new to the project. Read sections 1 to 4 first and
use the rest as reference.

1. [What you're working on](#1-what-youre-working-on)
2. [First day: get it running](#2-first-day-get-it-running)
3. [How it fits together](#3-how-it-fits-together)
4. [Making a change](#4-making-a-change)
5. [Testing](#5-testing)
6. [Debugging](#6-debugging)
7. [68k traps](#7-68k-traps)
8. [Routine upkeep](#8-routine-upkeep)
9. [Making a release](#9-making-a-release)
10. [Where to read more](#10-where-to-read-more)

## 1. What you're working on

NetScorch is a graphical web browser for 68k Macs. It reaches today's web
by itself, HTTPS included, with no proxy or helper computer. It is built
from Netscape's June 1998 source code with a new Mac front end, written in
C and cross-compiled on Linux with the Retro68 GCC toolchain.

| Target | |
|---|---|
| Minimum | 68030 with FPU (Mac IIci, 25 MHz) |
| Reference | 68040 (Quadra 650, 33 MHz) |
| System | 7.1 or later with Open Transport (not 7.0) |
| Memory | 12 MB partition, 16 MB preferred |

Two things shape most decisions:

- **The machine is small and slow.** A full HTTPS handshake takes about
  20 s on a IIci. Memory and CPU costs matter.
- **The 1998 code is very buggy.** Check it before you rely on it.

There is no JavaScript, on purpose.
[`claude/unimplemented.md`](../claude/unimplemented.md) lists what else is
missing.

## 2. First day: get it running

### Run the Linux tests (no Mac files needed)

Much of NetScorch can be built and tested as ordinary Linux programs.
Start here. You need `gcc`, CMake, Python 3 and `openssl`.

    git clone https://github.com/nerdistmonk/NetScorch68k.git
    cd NetScorch68k
    claude/hosttest/check.sh

It takes about a minute. Each test program prints a line ending
`as expected` or `checks passed`; `nethost: all N loads as expected` is
the last.

### Get Apple's Universal Interfaces

The Mac build **needs** Apple's Universal Interfaces (version 3.4 is the
one to use). The free substitute that comes with Retro68 has no Open
Transport, so it won't do. Apple's files can't be redistributed, so you
must obtain your own copy. They are part of Apple's MPW; the
[Retro68 README](https://github.com/autc04/Retro68#readme) explains what
to look for. You need its `Interfaces&Libraries` folder, copied with the
libraries' resource forks intact.

### Build the toolchain

Build [Retro68](https://github.com/autc04/Retro68) from source. Allow
an hour or more, depending on your machine, and 4 GB of free disk. On
Ubuntu 24.04:

    sudo apt install cmake ninja-build texinfo flex bison ruby libgmp-dev \
        libmpfr-dev libmpc-dev libboost-dev libboost-wave-dev \
        libboost-filesystem-dev libboost-thread-dev libboost-regex-dev \
        libboost-program-options-dev libboost-test-dev zlib1g-dev hfsutils
    git clone --depth 1 https://github.com/autc04/Retro68.git
    cd Retro68
    git submodule update --init --depth 1

Before building:

1. Copy `Interfaces&Libraries` into `InterfacesAndLibraries/`.
2. To save disk space, add `--disable-libstdcxx-pch` to
   `target_configargs` in the 68K GCC block of `build-toolchain.bash`.
   Without it the build writes hundreds of MB of headers that are never
   installed.

Then, still in the `Retro68` folder:

    mkdir ../Retro68-build && cd ../Retro68-build
    ../Retro68/build-toolchain.bash --no-ppc --universal --ninja

The toolchain ends up in `Retro68-build/toolchain`; `<dir>` below means
that folder's parent.

### Build NetScorch

In the NetScorch68k folder:

    cmake -DCMAKE_TOOLCHAIN_FILE=<dir>/toolchain/m68k-apple-macos/cmake/retro68.toolchain.cmake -B build .
    make -C build -j$(nproc)

The result is `build/NetScorch.bin`, a MacBinary application.

### Run it in an emulator

Use [Basilisk68k](https://github.com/nerdistmonk/basilisk68k). Stock
Basilisk II has unfixed bugs. You also need, from your own Mac or your own
sources:

- a Quadra 650 ROM, and a IIci ROM to test the minimum machine
- a System 7.6.1 disk image with Open Transport

The settings files and how to copy the app onto the disk are in
[`claude/test.md`](../claude/test.md). That file was written for the AI
assistant: where it mentions "uploads" or a prebuilt toolchain, follow
this handbook instead.

> **Never kill the emulator.** To classic Mac OS that is a power cut, and
> it corrupts the disk image. Quit NetScorch, choose Special > Shut Down,
> and wait for the emulator to exit.

## 3. How it fits together

    Mac app: windows, menus, event loop        cmd/macfe68k/browser.c
        |
    Netlib: HTTP, FTP, Gopher, cache, cookies  network/
        |        (HTTPS goes through BearSSL)  network/ssl, modules/bearssl
    Parser: bytes to tags                      lib/libparse
        |
    Style: CSS                                 lib/libstyle
        |
    Layout: tags to positioned elements        lib/layout
        |
    Front end: draws them with QuickDraw       cmd/macfe68k/qdfe.c, qdimg.c

A page travels down this list. A URL goes to netlib, which fetches it and
streams the bytes to the parser. Layout places the resulting elements and
calls the front end to draw them. Images are decoded by `modules/libimg`.

Everything runs from the event loop in `main()` in `browser.c`, which
polls the network (`NET_PollSockets`) between Mac events. A long
calculation therefore freezes the interface.

The engine talks to the front end through a table of functions
(`ContextFuncs`). `cmd/stubfe` supplies Netscape's blank versions and
`cmd/macfe68k` replaces the ones NetScorch uses.

Underneath sit:

- `nsprpub/`: Netscape's portability layer (threads, files, sockets over
  Open Transport).
- `cmd/macfe68k/compat/`, `posix68k.c`, `malloc68k.c`: fill gaps in
  Retro68's C library.
- `jpeg/`, `dbm/`, `modules/libpng`, `modules/zlib`: JPEG, the cache
  database, PNG and decompression.

`include/` holds the shared headers. `js/` and `sun-java/` hold only headers the engine still expects.
`cmd/macfe` is Netscape's original Mac front end; only some of its headers
are on the include path.

## 4. Making a change

### Where to look

| To change | Start in |
|---|---|
| Menus, windows, keys, toolbar actions | `cmd/macfe68k/browser.c` |
| How things are drawn | `cmd/macfe68k/qdfe.c`, `qdimg.c` |
| Toolbar art | `claude/tools/icons/toolbar.py` (generates `toolbar.r`) |
| Preferences dialog | `cmd/macfe68k/prefsdlg.c`, `prefsdlg.r` |
| Downloads, bookmarks | `cmd/macfe68k/download.c`, `bookmarks.c` |
| HTTP, cache, cookies | `network/protocol/http`, `network/cache`, `network/main` |
| Certificates and HTTPS | `network/ssl` |
| HTML parsing | `lib/libparse` |
| CSS | `lib/libstyle` |
| Page layout, tables, forms | `lib/layout` |
| Character sets | `lib/libi18n` |

Search [`claude/completed.md`](../claude/completed.md) before chasing a
bug; it may have been met before.

### Ground rules

- **Reproduce a bug before fixing it**, and confirm the fix the same way.
- **The specs are the judge.** CSS 1, HTML 3.2 and HTML 4.01 are followed
  to the letter. HTML5 only has to be readable and sensible.
- **Fix Netscape's code in place** where you can. Replace a part only when
  its design can't do the job.
- **No warnings, anywhere**, including old code and the analyzer build.
  Fix the cause rather than switching the warning off.
- **Keep `-O2`.** It finds uninitialised variables that `-O0` hides.
- **GCC only.** The project doesn't use Clang tools.
- **Linux is the only host**; 68k Mac OS is the only target.
- **Third-party code** in `modules/` is vendored. Read its `VENDOR.txt`,
  where there is one, before touching it.
- Netscape Public License 1.0 applies; see `LICENSE` and `LEGAL`.

### Before you commit

1. `claude/hosttest/check.sh` passes and prints no warnings.
2. The Mac build is clean:
   `make -C build 2>&1 | grep -c warning:` prints 0 after a clean build.
3. The analyzer build is clean (about four times slower):

       cmake -DCMAKE_TOOLCHAIN_FILE=<as above> -DANALYZE=ON -B build-analyze .
       make -C build-analyze -j$(nproc)

4. The change has been tried in the emulator.
5. If users can see it, update `docs/NetScorch Read Me` and `README.md`.

## 5. Testing

Use the cheapest test that can show the problem.

| Level | Covers | Doesn't cover |
|---|---|---|
| Linux harness (`claude/hosttest`) | Networking, TLS, CSS matching, image decoding, HTML tokenizing, character sets, bookmarks file | Layout, drawing, memory limits, Open Transport |
| Emulator, no CPU limit | Correct behaviour of the real app | Speed |
| Emulator at real speed (IIci, Quadra) | Timings | |

### Linux harness

`check.sh` compares this run with saved expected output. If a difference
is intended, review it, then accept it with `check.sh -u`.

To hunt memory errors, build a second copy with AddressSanitizer:

    cmake -S claude/hosttest -B /tmp/nhasan -DCMAKE_C_FLAGS="-fsanitize=address -g -O0"
    BUILD=/tmp/nhasan claude/hosttest/check.sh

### Emulator

- Serve the local pages with
  `python3 -m http.server 8000 -d claude/testpages`; the emulated Mac sees
  them at `http://10.0.2.2:8000/`.
- Each feature has a page there. `claude/test.md` says what each should
  show.
- For HTTP/1.1 behaviour use `claude/tools/modsrv.py`; Python's plain
  server hides chunked and gzip bugs.
- There are also FTP, Gopher and Hotline test servers in `claude/tools`.
- AppleBridge lets a script drive the emulated Mac and shut it down
  cleanly. See "AppleBridge" in `claude/test.md`.
- A build with `-DLAYOUT_REPORT=ON` writes what it draws to `layout.txt`,
  so layout can be checked as text instead of by screenshot.

## 6. Debugging

| Symptom | Likely cause and first step |
|---|---|
| "Assertion failure" alert | A failed `XP_ASSERT` or `PR_ASSERT`; the message names file and line |
| App quits silently | A failed C `assert` |
| Bomb box | Attach `gdb-multiarch` through the emulator's `--gdb-port` |
| Freeze | `claude/tools/hostpc.py` shows where it is looping |
| Memory keeps falling | `claude/tools/heapsnap.py`; compare three snapshots |
| App won't launch (error -192) | A resource at an odd offset; check with `claude/tools/rmap.py` |

For networking bugs, reproduce in the Linux harness first: ordinary gdb
and sanitizers work there, and `NETHOST_LOG=1` prints a trace. On the Mac,
writing lines to a `trace.txt` file (flushing each one) survives a crash.

Full recipes are under "Debugging" in `claude/test.md`.

## 7. 68k traps

Each of these has already cost someone time.

- **Keep `-fno-auto-inc-dec`.** Without it GCC can emit wrong m68k code;
  it corrupted large PNGs.
- **Keep `-msoft-float`.** The maths library is soft-float.
- **The 68k is big-endian.** A mismatched integer size reads the wrong
  half of a value.
- **Don't mix allocators.** Never `free` a `NewPtr` block or `DisposePtr`
  a `malloc` block.
- **Most of Retro68's POSIX file calls are stubs.** `posix68k.c` provides
  replacements.
- **Toolbox callbacks** pass arguments in registers and need an assembly
  entry stub (see `AsyncIOCompletion` in `nsprpub/pr/src/md/mac/macio.c`).
- **Use `NewCWindow`**; `NewWindow` gives only eight colours.
- **Resources must start at even offsets.** The build's `rsrcpad` step
  handles this; don't remove it.
- **Line endings:** Mac dialog text breaks on CR, Netscape's messages
  use LF.
- **`time()` returns local time**, not UTC.

More are under "Facts worth knowing" in `claude/test.md`.

## 8. Routine upkeep

- **Root certificates:** every few months run `network/ssl/mkroots.sh`,
  which rewrites `tlsroots.c`. Review the differences before committing.
- **Intermediate certificates:** refresh
  `network/ssl/intermediates.pem` when certificate authorities add new
  ones (at least yearly), then run `mkroots.sh`.
- **Vendored libraries:** watch for security fixes in BearSSL, libpng and
  zlib.

## 9. Making a release

The files in `release/` are:

- `NetScorch68k-1.0.dsk`: a disk image with the app and its Read Me
- `NetScorch68k-1.0.bin`: the app alone, in MacBinary
- `NetScorch Read Me`: a copy of `docs/NetScorch Read Me`

The Read Me uses classic Mac (CR) line endings; keep them when editing.
The version number is written out in the About box text in
`cmd/macfe68k/browser.r`, in the file names above and in `README.md`.

### Building the files

After a clean build, with `hfsutils` installed, from the project folder:

    cp build/NetScorch.bin release/NetScorch68k-1.0.bin
    cp "docs/NetScorch Read Me" release/

    dd if=/dev/zero of=release/NetScorch68k-1.0.dsk bs=1024 count=2880
    hformat -l "NetScorch68k 1.0" release/NetScorch68k-1.0.dsk
    hmount release/NetScorch68k-1.0.dsk
    hcopy -m release/NetScorch68k-1.0.bin :NetScorch
    hcopy -r "docs/NetScorch Read Me" ":NetScorch Read Me"
    hattrib -t TEXT -c ttxt ":NetScorch Read Me"
    humount

The image is the size of a 2.88 MB floppy. `-m` unpacks the MacBinary so
the app keeps its icon and type; `-r` copies the Read Me byte for byte.
For a new version, change the number in the file names and volume name.

## 10. Where to read more

The `claude/` folder holds the working notes. It was written for the AI
assistant that did the programming, but it is the most detailed record.

| File | Contents |
|---|---|
| [`claude/plan.md`](../claude/plan.md) | What is left to do, and open decisions |
| [`claude/test.md`](../claude/test.md) | Emulator setup, test pages, tools, debugging |
| [`claude/completed.md`](../claude/completed.md) | History of finished work and why it was done that way |
| [`claude/unimplemented.md`](../claude/unimplemented.md) | Missing features and known limits |
| [`claude/CLAUDE.md`](../claude/CLAUDE.md) | The owner's working preferences |
| [`CMakeLists.txt`](../CMakeLists.txt) | What is built, with comments explaining the flags |
