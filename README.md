![NetScorch](pics/scorchbw.png)
NetScorch68k is a web browser for 68k based Macintosh computers that uses Open Transport
and renders with QuickDraw. It is cross-compiled on Linux with the Retro68 GCC toolchain.

The only graphical web browser for System 7 with working source code available

## Downloads

- [NetScorch68k-1.0.dsk](release/NetScorch68k-1.0.dsk?raw=true): a disk
  image holding NetScorch and its Read Me
- [NetScorch68k-1.0.bin](release/NetScorch68k-1.0.bin?raw=true): the
  application alone, in MacBinary
- [NetScorch Read Me](release/NetScorch%20Read%20Me?raw=true): the user guide

![Alt text describing the image](pics/css.png)

## Supported Technologies

- GIF, PNG and JPEG image format
- HTML 3.2 and HTML 4.01 per W3C Specifications
- Basic HTML5 Interpreter
- xHTML 1.0 per W3C Appendix C specifications (xml is not supported)
- HTTP 1.0, HTTP 1.1, HTTPS
- CSS 1.X per W3C Specifications (Passes ACID 1 and the Meyer's CSS1 Suite)
- TLS 1.1 and 1.2 via BearSSL
- Gopher/GopherS
- FTP
- Hotline (Downloads and Trackers, TLS on port 5600, no social features)
- Markdown MD (text mode only atm)
- UTF-8 and older Windows, ISO 8859 and KOI8 character sets (Greek and Cyrillic are shown in Latin letters)
- Bookmarks (add, remove and open from the Bookmarks menu; a few are included)
- Search menu (DuckDuckGo, Bing, Yahoo, Kagi, Lycos, FrogFind, Wiby)
- Save Page (the page's HTML, without its pictures)
- Save Image (hold the mouse button on a picture)
- Copy Link (hold the mouse button on a link)
- Control Guide (Help menu): keyboard and mouse controls

## System Requirements
- Motorola 68030 w/FPU Minimum, Motorola 68040 is highly recommended if you plan to use TLS/HTTPS
- 24MB of System Memory (The Browser itself needs only 16MB)
- 10MB Hard Disk Space
- System 7.1 Minimum, System 7.6.1 preferred, System 8.1
- Open Transport 1.1.1 Minimum, 1.1.2 preferred
- Uses Quickdraw, works on any color depth
- Basilisk68k required if you plan to emulate MacOS due to unfixed bugs in Basilisk II.

## Building

You need the Retro68 m68k toolchain and CMake.

    cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake -B build .
    make -C build

This produces `build/NetScorch.bin`, a MacBinary application. It needs System 7.1
or later with Open Transport and a 12 MB memory partition (16 MB
preferred); see System Requirements above.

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
| `release` | The 1.0 downloads |
| `docs` | The user guide shipped with the app, and the [developer's handbook](docs/HANDBOOK.md) |
| `claude` | Plan, notes, tests and tools |

## Licence

Netscape Public License 1.0; see `LICENSE` and `LEGAL`.
Designed by R.Shaklfrd (nerdistmonk) with programming by Claude.

### Third-party code

This software is based in part on the work of the Independent JPEG Group.

zlib is © Jean-loup Gailly and Mark Adler; see `modules/zlib/LICENSE`.
libpng is © the PNG Reference Library Authors; see `modules/libpng/LICENSE`.

This product includes software developed by the University of California,
Berkeley and its contributors.

The BearSSL and dbm licences are in [third-party-licenses.md](third-party-licenses.md).

## Notice

This project is not associated with Netscape, AOL, or their parent companies.
NetScorch is designed by R.Shaklfrd (nerdistmonk) with programming by Claude.
