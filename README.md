# NetScorch

# Notice: Still under heavy development, not considered ready to ship until Milestone 5.
# Status: Milestone 3 underway (milestone 5 = release 1.0)

A web browser for 68k Macs, using a heavily rewritten NetScape
engine in it's core along with a large amount of in-house custom code. It is 
cross-compiled on Linux with the Retro68 GCC toolchain.

![Alt text describing the image](css.png)

## What it does

NetScorch is a web browser that uses Open Transport and renders with
QuickDraw. It handles:

- GIF, PNG and JPEG images
- HTML 3.2 and HTML 4.01 Fully supported as per W3C Specifications
- Lightweight Basic HTML5 Interpreter
- xHTML 1.0 supported per W3C Appendix C specifications (the XML variant is not supported as xml is not supported)
- HTTP 1.0 and HTTP 1.1 supported
- CSS 1.X fully supported as per W3C Specifications (Some lightweight CSS 2.X support is included too)
- HTTPS with TLS 1.1 and 1.2 supported via BearSSL
- Gopher and FTP protocols supported
- Supports multiple windows/basic GUI
- Markdown MD files in text mode currently
- Bookmarks (add, remove and open from the Bookmarks menu)
- The only graphical web browser on System 7 with working source code available

Not yet:

- editing or foldering bookmarks
- Markdown Graphics Mode

## System Requirements (Preliminary)
- Macintosh family computer with Motorola 68030-FPU or 68040 CPU
- 24MB of System Memory (The Browser itself needs only 16MB)
- 10MB Hard Disk Space
- System 7.5.3 Minimum, System 7.6.1 preferred, System 8.1
- Open Transport 1.1.2
- Uses Quickdraw, works on any color depth

## Building

You need the Retro68 m68k toolchain and CMake.

    cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake -B build .
    make -C build

This produces `build/NetScorch.bin`, a MacBinary application. It needs System 7.6
or later with Open Transport and a 12 MB memory partition (16 MB
preferred), so a Mac with at least 16 MB of RAM.

## Where everything is

The folder layout is Netscape's.

| Folder | What's in it |
|---|---|
| `cmd/macfe68k` | The Mac app: windows, menus, drawing, preferences, bookmarks |
| `cmd/stubfe` | Netscape's blank front end, for features NetScorch lacks |
| `lib` | Parsing (`libparse`), CSS (`libstyle`), page layout (`layout`), layers, character sets |
| `network` | HTTP, FTP, Gopher, file, cache, cookies and TLS |
| `modules` | Image and preference code, and the zlib, libpng and BearSSL libraries |
| `jpeg`, `dbm` | JPEG decoder and the database behind the cache and cookies |
| `nsprpub` | Netscape's portability layer |
| `include` | Shared headers |
| `js`, `sun-java` | Headers the engine still expects; there is no JavaScript or Java |
| `prototype` | The latest built app |
| `claude` | Plan, notes, tests and tools |

## Licence

Netscape Public License 1.0; see `LICENSE` and `LEGAL`.
Designed by R.Shaklfrd (nerdistmonk) and Programmed by Claude Opus.

## Notice

This project is not associated with Netscape, AOL, or their parent companies.
NetScorch is designed by R.Shaklfrd and programmed by Claude Opus.
