# NetScorch

# Warning - NOT READY FOR USE
# Status: Milestone 1 (out of 5 total milestones, milestone 5 = release 1.0)

A web browser for 68k Macs running System 7, reconstituted from Netscape's June 1998
client source. It is cross-compiled on Linux with the Retro68 GCC toolchain.

## What it does

NetScorch loads pages over HTTP through Open Transport and draws them with
QuickDraw. It handles:

- text styles, headings, lists, rules and tables, including background colours
- GIF and JPEG images
- links and forms
- scrolling, Back (Command-[) and Open Location (Command-L)

Not yet:

- JavaScript in pages
- HTTPS
- bookmarks
- preferences
- HTML5
- PNG and WebP format

NetScorch is not intending to be 1:1 identical with NetScape Communicator, since the
source code from 1998 does not include it's proprietary GUI, news, chat or security, a
new GUI is being made slowly, but news/chat/email are not part of this project's goals.

## Layout

- `cmd/macfe68k/`: the Mac front end and the NetScorch application, written for
  this port.
- Everything else is Netscape's code, trimmed to the files NetScorch compiles,
  with the fixes needed for GCC and the 68k made in place.

## Building

You need the Retro68 m68k toolchain and CMake.

    cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake -B build .
    make -C build

This produces `build/NetScorch.bin`, a MacBinary application. It needs System 7.6
or later with Open Transport and a 12 MB memory partition (16 MB
preferred), so a Mac with at least 16 MB of RAM.

## Trying it

The start page is `http://10.0.2.2:8000/`, which is the host machine as seen
from an emulator using slirp networking. To serve the test pages there, run
this on the host:

    python3 -m http.server 8000 -d claude/testpages

## Licence

Netscape Public License 1.0; see `LICENSE` and `LEGAL`.

## Notice

This project is not associated with Netscape, AOL, or their parent companies.
NetScorch is designed by R.Shaklfrd and programmed by Claude Opus.
