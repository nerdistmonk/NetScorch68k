# NetScorch

# Notice: Missing features like security currently, but it is usable as an HTML 4.01 browser.
# Status: Milestone 2 underway (out of 5 total milestones, milestone 5 = release 1.0)

A web browser for 68k Macs running System 7, using a heavily modified NetScape
engine in it's core along with a large amount of in-house custom code. It is 
cross-compiled on Linux with the Retro68 GCC toolchain.

![Alt text describing the image](css.png)

## What it does

NetScorch loads pages over HTTP through Open Transport and draws them with
QuickDraw. It handles:

- GIF and JPEG images
- HTML 3.2 and HTML 4.01 Fully supported as per W3C Specifications
- HTTP 1.0 and HTTP 1.1 supported
- CSS 1.X fully supported as per W3C Specifications (Some lightweight CSS 2.X support is included too)
- Gopher and FTP protocols supported
- Supports multiple windows/basic GUI

Not yet:

- HTTPS (Milestone 2)
- bookmarks
- PNG format
- Markdown Support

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
