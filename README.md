# NetScorch

# Notice: Still under heavy development, not considered ready to ship until Milestone 5.
# Status: Milestone 3 underway

NetScorch68k is a web browser for 68k based Macintosh computers that uses Open Transport
and renders with QuickDraw. It is cross-compiled on Linux with the Retro68 GCC toolchain.

The only graphical web browser on System 7 with working source code available

![Alt text describing the image](css.png)

## Supported Technologies

- GIF, PNG and JPEG image format
- HTML 3.2 and HTML 4.01 per W3C Specifications
- Basic HTML5 Interpreter
- xHTML 1.0 per W3C Appendix C specifications (the XML variant is not supported as xml is not supported)
- HTTP 1.0, HTTP 1.1, HTTPS
- CSS 1.X per W3C Specifications (Some lightweight CSS 2.X support is included too)
- TLS 1.1 and 1.2 via BearSSL
- Gopher and GopherS
- FTP
- Hotline (guest access, folder browsing and downloads)
- Markdown MD (text mode only atm)
- UTF-8 and older Windows, ISO 8859 and KOI8 character sets (Greek and Cyrillic are shown in Latin letters)
- Bookmarks (add, remove and open from the Bookmarks menu; a few are included)
- Search menu (DuckDuckGo, Bing, Yahoo, Kagi, Lycos, FrogFind, Wiby)
- Save Page (the page's HTML, without its pictures)
- Save Image (hold the mouse on a picture)
- Open File (from disk)
- Find on page (Edit menu)
- Control Guide (Help menu): keyboard and mouse controls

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

This produces `build/NetScorch.bin`, a MacBinary application. It needs System 7.5.3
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
| `prototype` | The latest built app |
| `docs` | The user guide shipped with the app |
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

#### BearSSL

    Copyright (c) 2016 Thomas Pornin <pornin@bolet.org>

    Permission is hereby granted, free of charge, to any person obtaining
    a copy of this software and associated documentation files (the
    "Software"), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish,
    distribute, sublicense, and/or sell copies of the Software, and to
    permit persons to whom the Software is furnished to do so, subject to
    the following conditions:

    The above copyright notice and this permission notice shall be
    included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
    NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
    BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
    ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
    CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
    SOFTWARE.

#### dbm

    Copyright (c) 1990, 1993, 1994
    The Regents of the University of California.  All rights reserved.

    This code is derived from software contributed to Berkeley by
    Margo Seltzer.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions
    are met:
    1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.
    3. All advertising materials mentioning features or use of this software
       must display the following acknowledgement:
       This product includes software developed by the University of
       California, Berkeley and its contributors.
    4. Neither the name of the University nor the names of its contributors
       may be used to endorse or promote products derived from this software
       without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
    ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
    ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
    FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
    DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
    OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
    HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
    LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
    OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
    SUCH DAMAGE.

## Notice

This project is not associated with Netscape, AOL, or their parent companies.
NetScorch is designed by R.Shaklfrd (nerdistmonk) with programming by Claude.
