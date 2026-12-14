# NetScorch68k

Work in progress: porting Mozilla classic (the June 1998 source drop) to 68k
Mac OS, cross-compiled on Linux with the Retro68 GCC toolchain.

This repo holds only our own work (patches, shims, build scripts, tests). It
does **not** contain the Mozilla source. You need the `mozilla-19980603`
Mac source archive, extracted (e.g. with `unar`), giving
`Mac Mozilla Source/mozilla`.

## Status

Compiled for 68020 with GCC 16 (Retro68). Seven test apps (`jpegtest`,
`nsprtest`, `jstest`, `ottest`, `nsprsock`, `layouttest`, `fetchtest`) have
been linked and run on System 7 (Basilisk68k):

| Library              | Result                                                    |
|----------------------|-----------------------------------------------------------|
| `jpeg`               | compiles; decodes a JPEG correctly                        |
| `nsprpub` (Mac layer)| links and runs: `PR_Init`, a thread, `PR_Sleep`, `PR_JoinThread` work (3 x 200 ms measured as 634 ms) |
| Open Transport (toolchain libs) | TCP connect, send and receive work (HTTP GET from the host) |
| NSPR sockets over Open Transport | `PR_NewTCPSocket`, `PR_Connect`, `PR_Send`, `PR_Recv`, `PR_Close` work through `macsockotpt.c` (HTTP GET from the host); a refused connection returns `PR_CONNECT_REFUSED_ERROR` instead of hanging |
| NSPR file I/O        | `PR_Open`, `PR_Write`, `PR_Seek`, `PR_Read`, `PR_Close` work (`tests/nspr`) |
| client layers (`tests/layout`) | layout, parser, style, network, xp, libimg, libpref and `js/src` compile (about 250 files) and link (`layouttest.bin`, about 2.6 MB); it parses and lays out a small HTML string and draws it with QuickDraw: heading, paragraph, bulleted list, rules (sunken bevel, solid black with `noshade`) and a bordered table with table, row and cell `BGCOLOR`, and a form with every control type (`doc 300 x 375`) that can be edited, toggled, submitted (the data is printed) and reset; Command-Q quits; `fetchtest` fetches a page from the host through netlib (`NET_GetURL`) and renders it the same way |
| `js/ref`             | links and runs: arithmetic, functions, arrays, regexp, `Math` and float printing correct (`js.c`, the shell, is not built) |

Known gaps:

- NSPR sockets run against the real Open Transport libs (`tests/nsprsock`).
  The OT stubs in `shims/linkstubs.c` apply only without `-DREAL_OT`; the
  Toolbox shims (`_MD_MacCloseFile`, `FSpLocationFromFullPath`) are in
  `shims/nsprtoolbox.c`; `NSFindSymbol` always fails (no CFM on 68k).
- NSPR's `AsyncIOCompletion` took its parameter block from the stack, but the
  68k File Manager passes it in A0 with an unknown A5. `macio.c` now has an asm
  entry stub (like the Time Manager one in `macthr.c`) under GCC.
- Open Transport `T_DISCONNECT` now wakes a blocked `PR_Connect` (it used to hang
  on a refused connection).
- NSPR's `ExitToShellPatch` no longer calls `CloseOpenTransport` under GCC:
  at quit the 68k ASLM glue is gone and the call hangs or bombs the guest.
  Apps must call `CloseOpenTransport` themselves before exiting.
- `macsockclient.c` (needs the external "macsock" library) and `macdll.c`
  (Code Fragment Manager loader) are not built.
- `MacintoshInitializeMemory` is a no-op: NSPR's memory allocator is not linked.
- `prmapopt.c`: Open Transport defines `TCP_NODELAY` as an enum, so the
  `#if defined(TCP_NODELAY)` check is disabled by the patch.
- `shims/fcntl.h` uses guessed `O_*` values; check them before relying on file I/O.
- Use `-msoft-float` for code that uses doubles (the JS test does): `-m68020`
  alone emits 68881 instructions, but the toolchain's libm is soft-float, so
  `floor()`/`sqrt()` results were read from `fp0` and came out wrong. This also
  suits Macs without an FPU.
- `jcparam.c` in `jpeg` has a pointer-type error modern GCC rejects.
- The compile-only script is run with `-std=gnu89`, which accepts implicit
  declarations, so "compiles" there does not prove Toolbox calls are right;
  the link test does.

Fixed so far (all in `patches/`): the `->>md.jb` typo in `_macos.h`; the
CodeWarrior inline asm in `macthr.c` and `mdmac.c` rewritten as GCC asm
(Time Manager callback now verified to run); `_MD_GET_PC`/`_MD_GET_SP` used
CodeWarrior's `jmp_buf` layout, but newlib's differs, which caused an address
error (type 3) on the first thread switch. `include/cdefs.h` tested only
`__GNUC_MINOR__ < 5`, so under GCC 16.0 it defined `__attribute__` away;
Retro68's `pascal` is `__attribute__((__pascal__))`, so every Toolbox Pascal
trap (e.g. `TextWidth`) in files that include it used the C convention and
corrupted the stack (type 3 crashes, `Delay` hangs). Fixed in `0004`.
`0005`: cell `BGCOLOR` is normally painted by a compositor layer
(`cell_bg_layer`); without a compositor `lo_DisplayElement` now fills the
cell with `FE_EraseBackground` (clipped to the refresh area) before drawing
its contents.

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
# jpegtest prints three pixel values: 0,2,125 / 127,129,128 / 249,248,132
# (press Return to quit)

# 4. NSPR test application (links the Mac layer, runs a thread)
mkdir /tmp/ns-nspr && cd /tmp/ns-nspr
cmake /path/to/NetScorch68k/tests/nspr -DTREE=/tmp/ns-tree \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/retro68/m68k-apple-macos/cmake/retro68.toolchain.cmake
make          # produces nsprtest.bin

# 5. JavaScript engine test
mkdir /tmp/ns-js && cd /tmp/ns-js
cmake /path/to/NetScorch68k/tests/js -DTREE=/tmp/ns-tree \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/retro68/m68k-apple-macos/cmake/retro68.toolchain.cmake
make          # produces jstest.bin

# 6. Open Transport test (needs a web server on the host, port 8000,
#    reached from Basilisk68k's slirp network as 10.0.2.2)
mkdir /tmp/ns-ot && cd /tmp/ns-ot
cmake /path/to/NetScorch68k/tests/ot \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/retro68/m68k-apple-macos/cmake/retro68.toolchain.cmake
make          # produces ottest.bin

# 7. NSPR socket test (same host web server; needs -DTREE like step 4)
mkdir /tmp/ns-sock && cd /tmp/ns-sock
cmake /path/to/NetScorch68k/tests/nsprsock -DTREE=/tmp/ns-tree \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/retro68/m68k-apple-macos/cmake/retro68.toolchain.cmake
make          # produces nsprsock.bin
```

Run `nsprtest` and press Return at each prompt. Expected output: `main reached`,
`PR_Init ok`, `thread created`, `worker A: 1..3`, `joined, counter=3`, `DONE`.
`ottest` needs the Shared Library Manager and Open Transport 68K libraries (System 7.6 has them) and prints the HTTP response size.
`jstest` evaluates a few scripts and prints each result (e.g. `Math.sqrt(2) => 1.4142135623730951`).

## How the tree is made to build

The source was written for CodeWarrior, so `scripts/flags.sh` fakes
`__option()` and `__declspec`, renames `dprintf` (clashes with POSIX) and uses
`-std=gnu89` (GCC 16 defaults to C23, where `bool` is a keyword). `shims/`
provides the few Metrowerks headers that don't exist in Retro68. The patch in
`patches/` fixes what shims cannot (see above).

## Resuming this work (notes for a new session)

**Goal:** a real page renderer on 68k System 7: fetch over NSPR sockets,
lay out with Mozilla's `lib/layout`, draw with QuickDraw.

**Where it stands:** NSPR, JS, JPEG, Open Transport, sockets and file I/O are
proven on the emulator. `tests/layout` (`render.c`) feeds a small HTML
string through the real parser and layout into `qdfe`, and the Page window
shows the heading, paragraph, bullets and rule correctly. `fetchtest`
(`fetch.c`) loads `http://10.0.2.2:8000/` through netlib: `NET_GetURL` with
`FO_PRESENT`, converters `TEXT_HTML` -> `INTL_ConvCharCode` and
`INTERNAL_PARSER` -> `PA_BeginParseMDL`, driven by `NET_PollSockets` and
`fe68k_FireTimeouts` over NSPR sockets and real Open Transport; serve
`tests/layout/www` on the host (`python3 -m http.server 8000`). The front end
must set the `XP_App*` globals (`gui.h`) before the first HTTP request, as
macfe's `uapp.cp` does: `net_build_http_request` asserts `XP_AppCodeName`,
and a failed assert ends in a silent `ExitToShell`. `shims/fetimer68k.c`
implements `FE_SetTimeout`/`FE_ClearTimeout` on `TickCount` (replacing
`stubfe/stubtime.c`); the app calls `fe68k_FireTimeouts()` from its loop.
`NET_ClientProtocolInitialize` (`fe68k.c`) registers HTTP and memory-cache
only; `cvmime.c` is not built, so `NET_RegisterMIMEDecoders` is unavailable.
QuickDraw italic leans past its advance width, so `qdfe.c` adds the overhang
to the end of italic runs (`MeasureText`) and to `rbearing`. Stand-ins so far: `shims/xpfile68k.c` (XP_File layer over the
File Manager, replacing the PowerPlant-based `xp_file_mac.cp`),
`shims/mochastubs.c` (script security checks are permissive, no signed
scripts), `shims/fe68k.c` (no-op plugins, passwords, bookmarks, PNG, print
translation), `shims/psimgcb68k.c` (no-op print image callbacks), and
Netscape's own `modules/security/freenav` stubs (so SSL and MD5/SHA1 are
stubs; `https:` is unavailable and the hashes fail). The libi18n unicode
tables load from Mac resources, which this build does not have yet.
`shims/qdimg.c` is the real QuickDraw image callbacks (`IMGCB`); it expects
a 16-bit direct (1-5-5-5) colorspace, and icons are not drawn yet.

`shims/qdfe.c` builds the QuickDraw `MWContext` (`qdfe_new_context(port)`): it
copies stubfe's table and overrides text metrics/drawing, background, HR,
bullets, borders, table/cell borders and form elements, and creates the
16-bit image context.
Elements are drawn in document coordinates (scroll with `SetOrigin`); no
compositor is used. A shaded HR is a 1-pixel sunken bevel in the page
background's shades. Text, background, HR, bullets, table borders and form
elements are verified on the emulator; `DisplayEdge` (frameset dividers) is
still a no-op. Table borders follow the table's `border_style` (HTML
default `outset`, in the page background colour) with per-side widths; cells
get the inset counterpart. Layout draws a cell's contents before calling
`DisplayCell`, so `DisplayCell` draws only the border. Cell `BGCOLOR`
(including colours inherited from the table or row) is filled by layout
(`0005`) through `EraseBackground`; cell `BACKGROUND` images are not drawn,
and cellspacing gaps show the page background. The test
windows are `NewCWindow`s: a basic `NewWindow` port maps `RGBForeColor` to
the eight QuickDraw colours, so bevel greys would come out black or white.

Form elements are drawn in System 7 style, not created as Toolbox controls.
Buttons, pop-ups and lists
use the system font; text fields and textareas use Monaco 9, so `SIZE` and
`COLS` are exact character cells. The front end owns text values
(`current_text`, started from the default) and option selection (started
from `def_selected`); layout owns checkbox/radio state. Reset and toggle
update the value and redraw. Lists show the first `SIZE` options with no
scroll bar; `FILE` is a field plus a Browse button; hidden, keygen and
object elements take no space.

Interaction: the app's event loop passes clicks to `qdfe_click`, keys to
`qdfe_key`, idle time to `qdfe_idle` and updates to `qdfe_refresh`.
Clicking a text field or textarea gives it a TextEdit record (Monaco 9;
`MAXLENGTH` is enforced) that is written back to `current_text` when the
value is read or focus leaves. Buttons invert while pressed; checkboxes,
radios (through `LO_FormRadioSet`), pop-ups (`PopUpMenuSelect`) and lists
(Command- or Shift-click toggles a row in `MULTIPLE` lists) update and
redraw. Submit returns `LO_SubmitForm`'s data, which layouttest prints
instead of navigating. Reset calls `LO_ResetForm`, which goes through
`ET_SendEvent`: with JavaScript enabled the event is queued for mocha, and
as mocha is never started here it is dropped. layouttest therefore calls
`PREF_Init(NULL)`, sets `javascript.enabled` to false and calls
`LM_InitMocha` at startup (the real front end's order), so form events run
their closures at once.

**Next steps:** list scroll bars. Later: real MD5/SHA1, `pref_InitInitialObjects` defaults, the
unicode tables, TLS.

**Known gaps** (in the QuickDraw front end and test apps):
- Text fields don't scroll sideways: typing past the box edge is stored
  but not shown.
- Password fields support typing at the end and Backspace only.
- No Tab between fields; Return doesn't submit.
- `FILE` fields can't be focused and Browse does nothing.
- Lists have no drag-select.
- Submit prints the form data; it doesn't load the result.
- JavaScript is off in layouttest, so form events never reach scripts.
- Lists show the first `SIZE` options with no scroll bar.
- Disabled form elements grey their text only; frames stay black.
- Hidden, keygen and object form elements take no space.
- Cell `BACKGROUND` images are not drawn; cellspacing gaps show the page
  background.
- `DisplayEdge` (frameset dividers) is a no-op.
- Icons are not drawn.
- The test apps don't scroll; fetchtest's page runs past its window.

**Facts worth knowing**
- Source drop has CR line endings and MacRoman; `prepare-tree.sh` converts
  them. Use the LF copy for grep. There is no `lib/libnet`; networking is
  `network/main`, `cache`, `protocol/*`, `cnvts`.
- The client JS engine is `js/src`, not `js/ref`; its `pr*.c` files duplicate
  NSPR's and are excluded, except `prmjtime.c`.
- Product defines come from `build/mac/NSCrossProductDefines.h`; they are in
  `shims/mozprefix.h`, force-included for client code (not for NSPR). It
  includes `<OpenTransport.h>` first because of an `SIGHUP` clash with newlib.
- Drawing goes through the per-context `ContextFuncs` table. `cmd/stubfe`
  supplies most front-end stubs; `shims/stubfe_extra.c` adds nine handlers it
  lacks.
- `laybuiltin.c` is SHACK-only and excluded. C++ files are untried.
- Link with `--whole-archive` or the unresolved list is meaningless.
- Build flags: `-m68020 -msoft-float` (plain `-m68020` emits 68881 code).
- Build `tests/layout`: `scripts/prepare-tree.sh "<Mac Mozilla Source>/mozilla" /tmp/ns-tree3`, then
  `cmake tests/layout -DTREE=/tmp/ns-tree3 -DCMAKE_TOOLCHAIN_FILE=<retro68.toolchain.cmake>` and `make`
  (toolchain from GCC-Lite, `PATH` must include its `bin`). The source drop is the June 1998 Mac drop.
- Old Mozilla code builds with `-w`; my own shims must stay warning-free under `-Wall -Wextra`.
- Emulator: shut the guest down via Special > Shut Down, never kill it.
- Retro68 console apps: call `printf` before creating any window. If stdio
  first opens its console window while another window exists, the guest hangs.
- Debugging on the guest: append trace lines to a file (`fopen`/`fclose` each
  time) and read it from the disk image with hfsutils after a clean Shut Down;
  it survives crashes. Toolbox trap calls can be checked with
  `m68k-apple-macos-objdump -d` (a Pascal trap must reserve a result slot).
- Launch apps from the Finder by typing the name and Cmd-O.
- Commit and push only when asked, with the Co-authored-by trailer.
- 68k Toolbox callbacks get arguments in registers with unknown A5; they need
  an asm entry stub. Call `CloseOpenTransport` from the app, not NSPR's exit.
- Build `tests/layout` with `-DTREE=<prepared tree>` only.
- `make` in a `tests/*` build dir also builds `<app>_APPL`, giving `<app>.bin`
  (MacBinary) for `hcopy -m`.
- Lint own code: take the compile line of a mozlib file (`make VERBOSE=1`),
  swap `-w` for `-Wall -Wextra`, compile each `shims/*.c` and
  `tests/layout/*.c`; warnings from `<tree>/` headers are old Mozilla code.
  Unused parameters are written `int /*name*/`.
- An app that quits silently right after a step has usually failed an
  `assert`: newlib's `__assert_func` calls NSPR's `abort` (`mdmac.c`), which
  calls `exit` -> `ExitToShell`. The Finder stays alive; no bomb box.
- Netlib tracing: `TRACEMSG` goes through `net_Trace` in
  `network/main/mktrace.c` (`PR_LOG`). For a debug build, point it at a
  file-appending function in the test app, then restore it from the source drop.
- fetchtest ends in `while (!Button());`, which polls: a quick synthetic click
  is missed, so hold the button (`xdotool mousedown 1; sleep 1; xdotool mouseup 1`).
  layouttest runs an event loop and quits on Command-Q (`xdotool key alt+q`).
  After boot, the first xdotool click reaches the guest at (-1,-1) and
  misses; make a throwaway click first.
- Build with a plain `make`: `make layouttest` relinks the `.gdb` but leaves
  `layouttest.bin` stale.

**Environment:** toolchain is the prebuilt Retro68 in nerdistmonk/GCC-Lite
(`retro68.md`; GCC 16.x, CMake and GCC only, Linux only). Test in
Basilisk68k with the System 7 disk, and always quit the guest via Special >
Shut Down (never kill it, which corrupts the image). Host web server on port
8000 is reached as 10.0.2.2. The builds must be warning-free.

## Emulator test loop

Emulator: `nerdistmonk/basilisk68k` (`build/release/basilisk68k`). ROM
`Q650.rom` and the disk `system7.img` (unpacked from the user's
`SYSTEM7.bz2`, 512 MB HFS, volume "untitled", System 7.6 with Open Transport)
are user uploads, not in any repo. Prefs file:

```
rom /path/Q650.rom
disk /path/system7.img
ramsize 67108864
modelid 30
cpu 4
fpu true
screen win/640/480
nogui true
nocdrom true
nosound true
ignoresegv true
jit false
ether slirp
```

1. With the emulator **stopped**, install apps: `hmount system7.img; hdel app;
   hcopy -m app.bin :app; humount` (read files back with `hcopy -t`).
2. Start `Xvfb :99 -screen 0 1280x1024x24` and, for `fetchtest`,
   `python3 -m http.server 8000` in `tests/layout/www`.
3. Boot: `DISPLAY=:99 basilisk68k --config prefs` (needs about 3.5 minutes).
   The 640x480 Mac screen sits at +320+272 on the Xvfb root:
   `import -window root f.png; convert f.png -crop 640x480+320+272 +repage s.png`.
4. Launch from the Finder: `xdotool type --delay 150 <name>; xdotool key alt+o`.
5. Quit the app (held click), then Special > Shut Down with
   `claude/cputest/mac_shutdown.sh` from the basilisk68k repo, and wait until
   the emulator process has exited. Stop Xvfb only after that: killing the
   display kills the emulator, which is a power cut for the guest.

## Licence

The Mozilla source is under the Netscape Public License 1.0, and the patch
modifies files from it. No licence has been chosen yet for the remaining
original files in this repo.

## Open Transport on 68k

Retro68's `libOpenTransport.a` calls the Shared Library Manager through
`__SLM11FuncDispatch`, which is in `libOpenTransportApp.a`, so the plain C
entry points (`OTBind`, `OTSnd`, ...) work. The same library also drags in
C++ internals that need `__SLM11{VTable,Extbl,Constructor,Destructor}Dispatch`
and `operator delete`; apps never call those, so `shims/otglue.c` defines
them as stubs that stop in the debugger. It also defines `errno`/`t_errno`,
which the OT libraries expect as plain globals. Link order:
`OpenTptInet OpenTransport OpenTransportApp`.
