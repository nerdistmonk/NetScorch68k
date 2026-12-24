# Testing NetScorch

NetScorch is tested in Basilisk68k (`nerdistmonk/basilisk68k`), using the
`Q650.rom` ROM and a System 7.6 disk with Open Transport (`system7.img`, a
512 MB HFS volume named "untitled"). The ROM and disk are user uploads and
aren't in any repo. Prefs file:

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

That is a fast Quadra 650 with 64 MB. To test as the minimum machine, a
IIci at its real speed, use a second prefs file with these lines changed or
added (`IICI.rom` is also a user upload):

```
rom /path/IICI.rom
ramsize 67108864
modelid 5
cpu 3
cpulimit true
cpuspeed 25
```

The IIci boots in about 2 minutes, with its screen in black and white.
For the Quadra 650's real speed, use the first file with `cpulimit true`
and `cpuspeed 33`.

## Setting up from scratch

A new session starts with nothing installed. You need:

1. **The user's uploads** (not in any repo; ask for them): `Q650.rom`,
   `IICI.rom`, `SYSTEM7.bz2` (the System 7.6.1 disk, unpacks to
   `system7.img`) and `devkit.bz2` (Apple's headers and libraries as an HFS
   image, `devkit.img`). Unpack them into a work folder such as `/root/work`.
   One more upload is only for reference: the Inside Macintosh books.
   Two more are references for rendering work: `html.tar.bz2` (the HTML
   3.2 and 4.01 specs plus the HTML 3.2, 4.0 and 5 kitchen-sink test
   pages; `mkdir /root/work/html && tar xjf html.tar.bz2 -C
   /root/work/html` gives `/root/work/html/html`) and `CSS1-spec.tar.bz2`
   (the W3C CSS1 Recommendation; unpacked into `/root/work/css1` it is
   `CSS1-spec/TR/CSS1/index.html`). The CSS1 test
   pages are in `claude/testpages/css1/` (green = pass; page 1,
   selectors, passes; the rest wait for CSS Stage 2, see `plan.md`).
   The original June 1998 source drop isn't used any more (see
   `plan.md`).
2. **Host packages:** `apt install cmake gcc p7zip-full unar hfsutils hfsprogs xvfb
   xdotool imagemagick gdb-multiarch`. The build uses the host's gcc for
   one small tool, `rsrcpad`.
3. **Retro68:** clone `nerdistmonk/GCC-Lite` and follow its `retro68.md`:
   unpack the prebuilt toolchain (to `/opt/r68/toolchain`), then run
   `universal-setup/install-universal.sh devkit.img`. About 22 "Cannot
   convert" messages and one about `fenv.h` are expected.
4. **Basilisk68k:** it needs SDL3, which Ubuntu 24.04 doesn't package. Build
   SDL3's `release-3.2.x` branch from `libsdl-org/SDL` with CMake and install
   it to `/usr/local`. Then clone `nerdistmonk/basilisk68k` and run
   `./build_release`; the emulator is `build/release/basilisk68k`.
5. Write the two prefs files below, with paths to your work folder.

## Build

    PATH=<retro68>/bin:$PATH
    cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake -B build .
    make -C build -j$(nproc)

The whole app, Netscape's code included, builds with `-Wall -Wextra
-Wshadow -Wduplicated-cond -Wduplicated-branches -Wlogical-op` at `-O2`
(with `-fno-strict-aliasing`) and must stay warning-free. `-O2` finds
uninitialised variables that `-O0` hides, so never drop it to quiet one. Check with
`make -C build 2>&1 | grep -c warning:` after a clean build.

GCC's static analyzer (`-fanalyzer`) must be clean too. It is opt-in, as
it makes the build about four times slower: configure a second folder
with `-DANALYZE=ON` (same toolchain file) and build it after changing C
code. Fix what it finds with real checks or restructuring, not by turning
a warning off. Its findings depend on its budget, so an edit can bring up
a new one somewhere else nearby.

## Run

1. With the emulator **stopped**, install the app:
   `hmount system7.img; hdel :NetScorch; hcopy -m build/NetScorch.bin :NetScorch; humount`.
2. Start the test web server, `python3 -m http.server 8000 -d claude/testpages`.
   The guest reaches it as `http://10.0.2.2:8000/`. NetScorch's default
   home page is FrogFind, so type that address, or set it as the home page.
3. Start `Xvfb :99 -screen 0 1280x1024x24`, then boot the emulator with
   `DISPLAY=:99 basilisk68k --config prefs`. Booting takes about 3.5 minutes.
   Some machines already run an Xvfb on `:99` (1280x800, with its
   Xauthority in `/tmp/xvfb-run.*/`); if `Xvfb` says the server is already
   active, use that one with `XAUTHORITY` set.
4. The Mac screen is the 640x480 area at +320+272 on the X display:
   `import -window root -crop 640x480+320+272 s.png`. On another screen
   size it moves: find it with `xwininfo -root -tree | grep Basilisk68k`
   (on the 1280x800 Xvfb it is at +319+133).
5. Double-click the NetScorch icon in the Finder; the start page is up
   within about 25 seconds on either machine. The first xdotool click after boot is often lost, so make a
   throwaway click first. Command-key shortcuts are sent with `xdotool key alt+<key>`:
   `alt+l` is Open Location (then `alt+a`, type the URL, Return), `alt+q`
   quits. Menus need a press, a vertical drag and a release: a plain click
   doesn't hold them open, and moving sideways along the menu bar opens the
   next menu. Clicks on Finder icons can fail to select them, even when
   held for 0.3 s (seen on the IIci setting; perhaps the press arrives
   before the guest has seen the move, untested). Typing the icon's name
   to select it, then `alt+o`, always works.
   If the emulator's title says "mouse grabbed", xdotool moves no longer
   land where aimed (the guest pointer moves relatively); AppleBridge's
   `ab.click` still works, but held menus then can't be driven.
6. Quit with Command-Q, then shut down with Special > Shut Down
   (`claude/cputest/mac_shutdown.sh` in the basilisk68k repo). Wait for the
   emulator process to exit before stopping Xvfb. **Never kill the emulator**:
   that is a power cut for the guest and corrupts the disk image.

### HTTPS in the emulator

- The guest has no DNS, so give the test host a name in a Hosts file: a
  TEXT file `:System Folder:Hosts` holding `nstest.lan<TAB>A<TAB>10.0.2.2`
  (Open Transport reads it at boot).
- Make the certificates for that name: `bash claude/hosttest/mkcerts.sh
  DIR nstest.lan` (the NAME argument defaults to localhost). For an
  expired one, sign a certificate with `openssl ca` and fixed
  `-startdate`/`-enddate` in the past.
- Serve them with the host harness's TLS server on its usual ports (RSA,
  ECDSA, wrong name, self-signed, expired), then load
  `https://nstest.lan:PORT/`. Without the test CA every page shows the
  certificate error page; "Load the page anyway" then loads it.
- To trust the test CA, put it in `:Trusted Certificates` beside the app
  (with the emulator stopped): `hcopy -t DIR/ca.crt ":Trusted
  Certificates:Test CA"` (`-t` gives Mac CR line ends, also accepted). A
  DER file goes in with `hcopy -r`. The folder is read at launch.
- On a first run (no `Random Seed` file in the volume root) HTTPS needs
  randomness first: about 13 s of mouse movement, or 64 clicks and keys,
  else the "no randomness" alert. The seed is saved at quit, so later
  runs work at once.
- The expired-certificate page shows the Mac's clock in UTC: a quick
  check that the time zone is read right.
- Mixed content and the padlock: run `modsrv.py claude/testpages 8001
  8443:CERT.pem` (each extra `PORT:PEM` argument is a TLS port; the PEM
  holds the certificate and key, named for the guest's Hosts entry).
  `secure.html` on the TLS port shows the padlock at the left of the
  status strip and links to `mixed.html` (an `http:` image),
  `mixedbg.html` (an `http:` BODY background), which load their plain
  part from `10.0.2.2:8001` and show no padlock, also after Back, and
  `mixedcss.html`, whose `http:` stylesheets are blocked (no red text,
  padlock on). Its two forms
  post to http (the "insecure POST" alert) and to https (no alert).
- HTTPS proxy: set Preferences > Proxies to manual with the HTTPS
  proxy `10.0.2.2` port `8001`; modsrv's log shows `CONNECT
  host:port`. Put the setting back afterwards: with the emulator
  stopped, the `network.proxy.*` lines in `:NetScorch Preferences` can
  be deleted (`hcopy -r` out and back, type TEXT).

## Test pages

- `index.html`: text styles, list, rule, table with colours, JPEG and
  transparent GIF, and links.
- `long.html`: a long page, for scrolling.
- `big.html`: 68 KB of text paragraphs (600 of them, "START" to "END of
  big"). For timing big pages and content codings: about 13 KB gzipped.
- `form.html`: every form control.
- `submit.html`: Return in a text field, four forms with the expected
  result beside each.
- `edit.html`: the Edit menu. A text field, a MAXLENGTH=5 field, a
  password field and a textarea; Submit shows the values in the server log.
- `cookie.html`: sets a cookie lasting until 2030 with a META Set-Cookie.
  After quitting, `MagicCookie` in the app's folder should list
  `nscookie hello` with expiry 1924991999 (give or take the clock
  difference with the server), and after the next launch requests send it.
- `many.html`: 2,000 images, each a new URL (`test.gif?n=...`), so each
  is its own request, cache entry and history entry. A stress test for
  netlib, the image library and history (it grows the history file past
  its 64 KB buffer pool). Takes about two minutes on the Quadra. See
  plan.md for the faults it shows today.
- `plain.txt`: plain text with HTML tags, an entity and an indented line;
  all should show literally in a fixed-width font. Also copy it to the
  disk and open it as a `file:` URL (the type comes from the extension).
- `imgform.html`: a text field and an `<INPUT TYPE=IMAGE>` with a 4-pixel
  border. Clicking the image submits `q=hello&go.x=N&go.y=N`, N being the
  point inside the image, border not counted (see the server log).
- `entity.html`: named entities, decimal and hex references, bare `&`,
  and a raw Latin-1 byte. Line 7 shows three ticks (√), then `&check`
  and `&checkmark` as typed. Clicking line 8's link requests
  `tables.html?a=1&copy=2&check=3&reg=4` followed by ® (see the server
  log). `utf8.html`: UTF-8 text with a META charset:
  accents, stand-ins (`EUR5`, `1/2`, `->`), dropped invisible characters
  and `?` for what has no stand-in. The same text with no label
  (`utf8bare.html`, sniffed) and with a byte order mark (`utf8bom.html`)
  should look the same. `latin1.html` and `ascii.html` are windows-1252
  bytes labelled iso-8859-1 and us-ascii. `charform.html` (UTF-8) and
  `charform1.html` (windows-1252) submit a field; each page shows what
  the server log should get. Add `?1`, `?2`... to the URL for a fresh
  load rather than the cache.
  Load these from the plain server on 8000: `modsrv` labels every page
  `charset=utf-8`, which changes how they convert.
- `m1.html`: page `BGCOLOR` (pale yellow), an animated GIF (`anim.gif`) and
  images in a table, for milestone 1.
- `cellspace.html`: table, row and cell colours and a table `BACKGROUND`
  with `CELLSPACING`; the gaps must show the table's backdrop. Needs the
  Quadra setting (the IIci screen is black and white).
- `cookieask.html`: sets a cookie; with Cookies set to "Ask me" in
  Preferences, the prompt must appear and Accept/Decline must hold.
- `prefsappear.html`: page colours, fonts and links, for the
  Appearance panel (fonts, sizes, "Always use my colours").
- `prefstable.html`: table, row and cell colours and backdrops. With
  "Always use my colours" on, none may show and the server log must show
  no fetch of `test.gif` after the page.
- `prefsimg.html`: images, for the Images panel (autoload off shows
  placeholders, even for images already in a cache).
- `helper.nst`: plain text served as `application/octet-stream`. Add a
  helper in Preferences > Helpers (type `application/x-nst`, extension
  `nst`, Open with SimpleText); downloading it must save it and open it
  in SimpleText, both when SimpleText is running (Apple Event) and when
  it isn't (launch).
  - In the background: launch SimpleText over NetScorch, then
    `ab.open_url('http://10.0.2.2:8000/helper.nst', wait=4)`. The server
    log shows the fetch and NetScorch's icon flashes in the menu bar; the
    Save dialog appears only once NetScorch is brought forward. A
    `QUIT:NSRC` instead must quit without showing it.
- `loadimages.html` and `loadimages2.html`: View > Load Images. Turn
  "Load images automatically" off (no need to clear the caches). Page 1's
  image is a placeholder until Load Images, which is then greyed; page 2's
  image stays a placeholder, and the server log shows no fetch of
  `test.gif?loadimg2`.
- `test.gif` on its own (`http://10.0.2.2:8000/test.gif`): must show
  in the window, titled "GIF image 64x64 pixels", not a Save dialog.
- An image bigger than 1024x768 opened on its own must show scaled down
  to fit 1024x768, titled with its real size; the same image inside a
  page must stay full size.
- `png.html`: PNGs at natural size, scaled up and down (alpha over a
  table cell's colour), interlaced (drawn pass by pass), and the PngSuite
  copies in `png/`. `pngbg.html`: a PNG with alpha as the page backdrop,
  blended onto yellow. Each PNG in `png/` opened on its own must show,
  titled "PNG image WxH pixels".
- `badgif.html`: the GIFs from `hosttest/gif/` (copied into `gif/`;
  copy them again after running `mkgifs.py`), broken ones included and
  each broken one twice so the second comes from the image cache. No
  assert or crash: `anim` animates, the truncated ones show what was
  decoded, `badcode2` is an empty box (the broken-image icon on its
  own).
- Dropping in the Finder (FREFs in `bundle.r`): with the emulator
  stopped, delete `Desktop DB` and `Desktop DF` (hfsutils; `hls` may hide
  them) so the Finder relearns the bundle, then `hrename` NetScorch and a
  GIF (type `GIFf`), a JPEG (`JPEG`) and a PNG (`PNGf`) into `:Desktop Folder:` so they
  sit on the desktop to drag. The first boot's Finder may hang while it
  rebuilds; `SHUTDOWN` and boot again. Drag slowly (stepwise `xdotool`
  moves) after a priming click. Afterwards move everything back (or
  delete it and run `install.sh`): NetScorch makes its cache, history
  and preferences beside itself.
- `overflow.html`: text after an image and `NOBR` runs wider than the
  window. Each word after them must start the next line; an unbreakable
  run (`bar<img>baz`, `bar<nobr>...</nobr>baz`) moves as a unit, and
  there must be no blank line between "4:" and its run. `#c4` jumps to
  the lower cases.
- `jsevent.html`: for JavaScript, which isn't built
  (`unimplemented.md`); kept as a page with handlers to load: clicking
  Test must do nothing.
- `hiddenctl.html`: form controls with `display:none` are submitted and
  their labels act on them; Tab skips them, and nothing is drawn at the
  top left. The page says which query Submit must give.
  `ddgchallenge.html`: DuckDuckGo's no-JS bot challenge (its markup and
  CSS, local pictures). Clicking pictures 1 and 3, then Submit, must give
  `image-check_386b...=on&image-check_6627...=on`.
- `linkimg.html`: pictures sized by CSS (`width:100%` in a 100x100 DIV)
  after a linked sheet (`linkimg.css`, `big300.jpg`, `big480.jpg`).
  Each must be 100x100, and the first line green, on a fresh load and
  on Reload (the sheet then comes back 304 Not Modified).
- `autosize.html`: images with CSS `height:auto`, `width:auto` and
  `height:inherit` (keywords, not lengths). Each must be a full 150x150
  square, not squashed to a line.
- `formsize.html`: CSS `width`/`height` on text fields, a submit, a
  `<BUTTON>` (case 10, submits `i=b`), a pop-up and a textarea (pixels and a percentage), each as wide as the
  red bar above it, text centred in the tall ones; a field in a 300px
  DIV and one with `width:auto` keep their SIZE; text stays on the line
  around a sized field. `gform.html` case 2 is 496 wide (Google's).
- `refresh.html`: DuckDuckGo's no-script META refresh (quoted URL,
  body hidden). It must go straight to `refresh2.html?from=noscript`
  (PASS), and Back must skip `refresh.html`. `refresh3.html`: a META
  after a style sheet, so layout meets it after netlib is done. It must
  go to `refresh2.html?from=delay;x=1` after 3 s (open_url takes about
  that long itself). `refresh5.html`: the same with 15 s. The Stop
  button must be lit, and pressing it must cancel the refresh (no
  `from=stop-failed` in the server log).
- `http://10.0.2.2:1/`: port 1 is blocked by netlib, so it should show the
  "access to the port number given has been disabled" alert.

## Debugging

- **Trace file:** in a debug build, append lines to `trace.txt` with
  `fopen`/`fputs`/`fflush`. The file survives a crash. After a clean shut
  down, read it with `hcopy -t :trace.txt`.
- **Crashes (bomb box):** start the emulator with `--gdb-port 1234` (this
  turns off the JIT, so the Mac runs slower) and connect with
  `gdb-multiarch`, typing `set endian big` before `target remote localhost:1234`.
  1. After boot, press Ctrl-C and read the `SysError` address from the trap
     table: `x/wx 0x1524`.
  2. Set `break *<addr> if ($d0 & 0xffff) == <error number>` and continue.
  3. When it stops, walk the `a6` frame chain (saved `fp` at `fp`, return
     address at `fp+4`).
  4. To turn those addresses into function names: find the code base by
     searching for bytes from a return address in `build/NetScorch.code.bin.gdb`,
     subtract the base, and run `m68k-apple-macos-addr2line -f -e build/NetScorch.code.bin.gdb`.
     The code is in segments (`.code00001`, `.code00002`; see `readelf -S`),
     each loaded at its own base. The stub returns at most 256 bytes per
     read, so search the guest's RAM from the host instead: in
     `/proc/<emulator pid>/maps`, the 64 MB mapping whose bytes at 0x800
     match a gdb read of 0x800 is guest address 0. The low-memory globals
     (`CurrentA5`, `ApplZone`) belong to whichever process was running
     when gdb stopped the Mac, not necessarily NetScorch.
     `fnhits.py` (below) does this search.
- **Breakpoints in a running app:** to break in a function, find the
  app's code base by searching guest RAM (as above) for the first bytes
  of a function from `NetScorch.code.bin.gdb`, then add its offset.
  Feed `gdb-multiarch` from a FIFO (`mkfifo`, `tail -f fifo | gdb ...`)
  so commands can be sent while it runs. In `commands` blocks, keep to
  `silent`, `printf` of registers and `continue`; a `printf` of guest
  memory that fails stops the script, so read memory only at addresses
  known to be good. Delete the breakpoints and `continue` before shutting
  the Mac down.
- **"Assertion failure" alerts** come from a failed `XP_ASSERT` or
  `PR_ASSERT`. The app's `debugstr` (in `browser.c`) shows each message once
  and carries on. It no longer calls `DebugStr`, which with no debugger
  installed is error type 12 with trap `ABFF`; a type 12 now means some
  other code called `DebugStr` directly.
- **An app that quits silently** has usually failed a C `assert`, which ends
  in `exit`.
- **Hangs:** to see where a hung guest is looping, run `hostpc.py`
  (below) while it hangs: it reads the PC from the emulator's memory,
  with no gdb. `fntrace.py` (below) finds where the hang starts.
  Command-Option-Escape by xdotool (`super+alt+Escape` after
  `windowactivate`) brings up Force Quit for a hung NetScorch, but the
  dialog ignores a plain `xdotool click`: hold the button
  (`mousedown 1`, `sleep 0.5`, `mouseup 1`). Never send it through
  AppleBridge, which then force-quits its own daemon. To check memory
  without stopping anything, read guest RAM from the host (the mapping
  found as above; the 64 MB one with "NetScorch" as a Pascal string at
  0x910, `CurApName`, is guest 0): `ApplZone` is the long at 0x2AA, its
  zone's free byte count is at offset 12, `ApplLimit` 0x130, `HeapEnd`
  0x114, `MemErr` 0x220. A guest that had to be killed boots to a "not
  shut down properly" alert that blocks AppleBridge until it's clicked
  (OK is at about +475+334 in the Mac screen); `fsck.hfs -y` a copy of
  each disk image first.
- **Memory leaks:** go straight to an object-level diff with
  `heapsnap.py` (below). Don't watch heap totals, try MacsBug, or chase
  crashes first; that cost two days on the Terminator 2 leak. Steps:
  1. Give NetScorch more memory for the test (`cmd/macfe68k/size.r`,
     e.g. 24 MB), so it survives enough reloads. Put it back after.
  2. Run `heapsnap.py find` just before LAUNCH. Load the page, reload once
     to settle, then `snap A.pk`, reload, `snap B.pk`, reload, `snap C.pk`.
     `heapsnap.py about` after each reload should match the About box.
     A steady drop means a leak; a 16 MB heap can mislead by going up and
     down.
  3. Run `heapsnap.py diff A.pk B.pk C.pk`. The strings in the leaked
     objects show what they are (page text, URLs, tags).
  4. Count a marker string from the page in a snap, and compare with how
     often it's in the HTML. That shows which part of the page leaks.
  5. Find the struct that owns the leaked buffers: search a snap and the
     freed blocks for their addresses. Layout elements live in 16 KB
     arenas (`MEMORY_ARENAS`). Freeing the arena doesn't free an
     element's malloc'd data; only `lo_ScrapeElement` does. So leaked
     layout data usually means an element list cut off before scraping.
  6. Check the suspect pointers in the live document from the host
     before changing code.

  The T2 leak, about 1 MB per reload, came from `lo_ScrapeElement` cutting
  a `LO_CELL`'s list at `cell_list_end`. That pointer went stale after
  `lo_RelayoutCell`, so table-cell text (infobox, navboxes) was never
  freed. This was fixed in commit 3f4af94.

## Tools

In `claude/tools`. The Python ones talk to AppleBridge (see the plan's
Testing section) and find its clone through `$AB_DIR` (default
`/root/work/AppleBridge`); run them from that folder or put it on
`sys.path`.

- Layout report, a text-only check of what is drawn (no screenshots):
  configure a second build with `-DLAYOUT_REPORT=ON`, install that app, and
  after each page it writes every item drawn, in paint order, to
  `layout.txt`. `layoutreport.py OUTDIR URL...` collects the reports (about
  2 s a page on the uncapped Quadra); `layoutcheck.py SUITE/css1
  OUTDIR/*.txt [-v]` compares block indents and spacing with Chrome. Its
  differences are leads to check against the spec: HR spacing, for one, is
  each browser's own. A report can be taken before a page has settled, so
  rerun a page before believing that it changed between two builds.
- `xhtmlcheck.py SUITE/xhtml-print/current/tests OUTDIR [-v]`: compares the
  words in layout reports of the W3C XHTML-Print tests with Chrome's (needs
  `google-chrome`). Serve `.htm` as `application/xhtml+xml` to test XHTML
  parsing, and give each URL a new query (`?x`) if the page was loaded
  before, or the cached copy and its old type are used.
- `css1score.py SUITE/css1 CSSHOST [-v]`: scores the CSS parser and
  cascade against Chrome on the CSS1 test suite's pages, with no emulator
  (about 2 minutes; needs `google-chrome`). `CSSHOST` comes from `cmake -S
  claude/hosttest -B /tmp/nethost-build && make -C /tmp/nethost-build
  csshost`. It doesn't check layout or drawing; see the top of the script.

- `install.sh [image]`: with the emulator stopped, put `build/NetScorch.bin`
  on the disk image (default `system7-ab.img` next to the repo) and check
  the image with `fsck.hfs`.
- `ab.py`: `cmd(verb)`, `readfile(path)`, `shot(png)`, `click(x, y)`,
  `type_text(text)`, `goto(url)`, `open_url(url)`, `reload()` and
  `wait_done()`, for use from Python.
  - `open_url` sends NetScorch a Get URL Apple Event (AppleBridge's
    `AESEND`) instead of typing, about 4x faster than `goto` on the
    uncapped Quadra. Use it unless the test is about the address field
    itself; it raises if NetScorch isn't running.
  - Open Documents (a file dropped on the app): `LAUNCH:<app>\t<doc>`
    for the launch case. For a running app, this daemon rejects
    `alias()`/`file()` ("malformed descriptor tree"), so send a raw
    FSSpec: vRefNum -1, dirID 2 (the volume root), Pascal name padded to
    63 bytes, e.g. `tools.mac_send_apple_event('NSRC', 'aevt', 'odoc',
    parameters="'----':[fss(«hex»)]")`.
  - `goto`, `open_url` and `reload` return when the status bar says "Document: Done"
    (`wait_done`: up to 6 s for the load to start, then until Done or
    `timeout`, default 300 s), so there are no fixed sleeps. A load that
    never visibly starts (an unchanged page from the cache) counts as
    done after the 6 s. Passing `wait=SECS` sleeps instead, as before.
  - If the guest pointer rests on an element with a TITLE, the status bar
    shows the title instead of Done and `wait_done` waits until its
    timeout. Move the pointer off the page first
    (`xdotool mousemove 1000 700`) or pass `wait=`.
  - Done is recognised by the hash of a 120x13 screenshot of the status
    bar, kept in `done-refs.txt`. The hash depends on screen depth, so a
    new setting (the IIci is 1-bit, the Quadra 8-bit) needs
    `learn_done("note")` once while its status bar shows Done.
  - Typing goes in chunks of 6 characters, 0.12 s apart.
    AppleBridge's `mac_type` sends 12 at a time, and NetScorch loses
    some of them.
- `runpages.py [-o DIR] [-t TIMEOUT] [-p POLL] URL|@FILE ...`: load each URL
  in turn (`@FILE` reads URLs from a file, one per line), waiting for
  Done, and screenshot each to `DIR/NN.png`. It also writes `times.txt`
  and `sheet.png`, a contact sheet three across, captioned with each URL
  and its time. One look at the sheet checks a batch of pages.
  Seen in Dec 2026 on `prefs-iici-big`: it waited out the full timeout
  on every page (Done not detected, perhaps `learn_done` not run for
  that setting); a plain `open_url` loop and a `montage` did the job.
- Don't drive the guest while the shutdown and `install.sh` step is
  running: a test sent in parallel once left the guest failing GURL
  (-1) and LAUNCH (-192); a clean reboot fixed it.
- `readfile.py <path>`: print a guest text file, e.g.
  `"untitled:NetScorch Preferences"`.
- `ghist.py`: list Global History (last and first visit, count, URL,
  title).
- `abping.py`: ping the AppleBridge daemon every second. Timeouts mean a
  guest app is hogging the CPU. Pings also fail while AppleBridge types
  (about 4 s per key on the IIci, with the app idle in `WaitNextEvent`),
  so stop the probe while typing a URL and restart it before pressing
  Return. A few failed pings right after LAUNCH are the Segment Loader
  loading the app, before `main`.
- `sampler.py SECONDS INTERVAL [OUT]`: with the emulator started with
  `--gdb-port 1234`, sample the guest's PC and frame chain, to see where
  the CPU goes. Not for timings: sampling slows the IIci about 3x.
- `heapsnap.py find|about|snap OUT|diff A B C`: read NetScorch's heap
  from the host (as root, no gdb). It walks malloc68k's pages and lists
  live objects; `diff` lists the objects allocated between A and B that
  are still alive and unchanged in C. See **Debugging**, Memory leaks.
- `hostpc.py [SAMPLES]`: sample the guest's PC and a6 frame chain by
  reading the emulator's memory from the host (as root). No gdb or
  `--gdb-port` needed, and the guest keeps running, so it works on a
  hang already in progress. With the JIT on, a tight loop's PC may be
  stale; restart with `--gdb-port` (JIT off) if the answer looks wrong.
- `fnhits.py LOG FUNC...`: with the emulator started with
  `--gdb-port 1234`, break on the named functions' returns and log each
  return value (d0) and caller. Start it at boot, launch NetScorch, then
  `touch LOG.go`; `touch LOG.stop` detaches. Steps in the script's header.
- `fntrace.py LOG FUNC...`: the same set-up, but logs each *entry* to the
  named functions in order, with the first four stack arguments: the way
  to see where a hang starts (the last lines before the log goes quiet).
  `touch LOG.exit` writes ExitToShell over the next breakpoint hit, which
  quits a hung NetScorch cleanly if the hang still calls a traced
  function. basilisk68k's gdb stub takes one connection only: after a
  detach, restart the emulator to attach again.
- `warnscan.py REGEX [FLAGS]`: recompile the Mac build's sources whose
  whole repo path matches REGEX (e.g. `'lib/layout/layform\.c'`; a
  bare `layform` matches nothing) with their real compile line, without `-w` and
  with FLAGS (e.g. `-Wreturn-type`, `-Wall -Wextra`), and print the
  warnings. The Mac build already uses the flags above, so this is for
  extra ones. Run after `make -C build`.
- `rmap.py build/NetScorch.bin`: list the app's resources, flagging any at
  an odd offset (the cause of the -192 launch failure).
- `gophersrv.py [PORT] [TESTPAGES] [NAME] [PEM]`: a Gopher server (port
  7070 by default; with a certificate and key in PEM, over TLS) with every kind of item, info lines, hostile names, text with
  and without the `.` end, a search, an image, a download, an empty
  item, over-long lines and a menu sent slowly; the docstring lists the
  selectors. Menus name the server as NAME: give `10.0.2.2` for the
  emulator.
- `hotlinesrv.py [PORT] [PEM]`: a fake Hotline server (port 5500 by
  default, transfers on the next) with fake trackers on 5498; with PEM,
  also over TLS on 5600 and 5601. The docstring lists what it serves.
- `ftpsrv.py [PORT] [TESTPAGES]`: an FTP server (port 2121 by default)
  over a fixed tree with fixed dates. The login picks how it behaves:
  `anonymous` gets `MLSD` and `EPSV`, `bob`/`secret` also sees
  `/private`, and `old` and `dos` (no password) get only `PASV` and
  `LIST` in the Unix or DOS format. `PASV` names a bogus address, so a
  client that doesn't use the control connection's host fails.
  `slow.bin` comes at 1 KB a second, to press Stop during.
- `modsrv.py DIR [PORT]`: a modern HTTP/1.1 server (port 8001 by
  default): kept-open connections, chunked HTML with each CR and LF sent
  separately, `?gz` for gzip, `?enc=` for any content coding (gzip,
  two gzip members, zlib, raw deflate, corrupt, truncated), framing
  faults (`&tecl`, `&cl2`, `/204`, a 304 with a length via `&lm`),
  chunked trailers (`&trailer`), caching headers (`&cc=`, `&age=`,
  `&vary=`, `&exp=`; `Cache-Control` comes before `Date`), redirects,
  `/reset` and `/reset-late` RSTs, a close after the page (`&fin`, or
  `&close` with `Connection: close`), a count of POSTs received
  (`/posts`), logins as `user`/`pass` under `/auth/KIND/` (`basic`,
  `md5`, `sha256`, `sess`, `old` for RFC 2069, `both` for several
  challenges, `stale`), any status from `/status/NNN` (`?retry=` for
  `Retry-After`, `&empty`, `&close`), a `Refresh` header from
  `/refresh?VALUE` (VALUE percent-decoded), a page to resume from
  `/ranged/X` (the first GET stalls after 200 of 467 bytes; then 304,
  and a 206, or with `?416` a 416, with `?200` the whole page; `&gif`
  sends it as an image), a file to save from `/download/X` (`type=`
  for `Content-Type`, `cd=` for `Content-Disposition`, `enc=` for a
  content coding, `size=N` bytes, `slow=S` seconds per KB, to watch the
  progress window); asked for a full URL (`GET http://...`), it acts
  as a proxy, and those logins become 407s with `Proxy-Authenticate`
  (see the top of the file). Python's
  `http.server` answers HTTP/1.0-style and hides chunked and gzip bugs,
  so test HTTP/1.1 work against this one. The guest reaches it as
  `http://10.0.2.2:8001/`.
- `logsrv.py DIR`: `http.server` on port 8000 that also logs each
  request's `Cookie` header. The directory argument is required.
- `fakedns.py`: the fake DNS on 127.0.0.1:5353 for the DNS test rig in
  the plan's Testing section; the names it answers specially are listed
  at the top of the file.

`claude/tools/icons` makes the app's icons. Run them from that folder;
each says how to use it at the top. `toolbar.py` and `appicon.py` are
self-contained. `docicon.py`, `derez.py`, `sheet.py` and `cicn.py` read
Netscape's artwork from the 1998 drop (`$NS1998`, default
`/tmp/drop/Mac Mozilla Source/mozilla`); their output is already in the
tree, so they are needed only to redo the document icon from that art.

- `toolbar.py cmd/macfe68k/toolbar.r [preview.png]`: the toolbar buttons'
  16x16 pixel art, written out as `toolbar.r`. Edit or add buttons there.
- `docicon.py [preview.png]`: the document icon, the end of `bundle.r`.
- `derez.py FILE TYPE ID...`: copy resources as Rez `data` statements;
  `imgicons.r` came from it.
- `sheet.py FILE large|small FIRST LAST out.png` and `cicn.py FILE ID...
  out.png`: draw a file's icons as PNGs, to browse for art to reuse.
- `macrsrc.py`: what they share (resource forks, palettes, PNG writing).

## The host harness (nethost)

`claude/hosttest` builds NetScorch's netlib natively for Linux (x86_64,
gcc), as `nethost`, a command-line program that fetches URLs through it.
It is built from the same `network/` sources, zlib, NSPR `ds`/`libc`, dbm
and `lib/xp` files as the Mac build. Only what lies under netlib is
replaced:
- `prshim.c`: NSPR over POSIX sockets, with NSPR's I/O layers (TLS is
  one).
- `stubs.c`: timers, preferences, the context.
- `unused.c`: everything else.

A netlib change can be checked in a second, before any Mac build.

    claude/hosttest/check.sh        # build, run cases.txt, diff with expected.txt
    claude/hosttest/check.sh -u     # accept this run as the new expected.txt

`check.sh` starts its own `modsrv.py` (port 8011), `http.server`
(8012, for the cache cases), `gophersrv.py` (8013) and `ftpsrv.py`
(8014), with a fresh cache, and prints `nethost: all
N loads as expected` or a diff. modsrv also serves over TLS on
8015-8018, with certificates `mkcerts.sh` makes for each run (no key is
committed): a test CA's for localhost, RSA (8015) and ECDSA P-256
(8016); the CA's for another name (8017); self-signed (8018). Two more
`gophersrv.py` serve over TLS, with the RSA (8019) and self-signed
(8020) certificates, as `{T1}` and `{T2}`. `hotlinesrv.py` listens on
8021-8024 (`{HL}`, and `{HM}` for members only), 5498 and, over TLS with
the RSA certificate, 5600 and 5601. Add a case
to `cases.txt`, run `-u`, and read the new line in `expected.txt` before
committing it. In `cases.txt`, `//@` (or a line of just `@`) is modsrv's
host:port, `%%` http.server's, `{G}` gophersrv's, `{F}` ftpsrv's and
`{S1}` to `{S4}` the TLS servers' (as `localhost:PORT`, since
certificates name hosts) and `{H}` modsrv's plain port under the name
`localhost` (for cookies shared with the TLS servers). By hand:

    cmake -S claude/hosttest -B /tmp/nethost-build && make -C /tmp/nethost-build
    /tmp/nethost-build/nethost [-c CACHEDIR] [-p NAME=VALUE] [-o PREFIX] \
        [-t SECS] [-m dont|normal|super] [-d DATA] [-l USER:PASS|-] \
        [-x HOST:PORT|-] [-s BYTES] [-i] [-a FILE] [-n] [-T SECS] [-P N] [-y TYPE] URL|-k ...

- **Output:** one line per URL: netlib's exit status (negative is an
  error from `merrors.h`), the server's status (0 means served from the
  cache unasked, 304 revalidated), type, encoding, `Content-Length`, and
  the size and FNV-1a sum of the decoded body, then ` secure` if the
  page counts as secure (its history entry's `security_on`). Alerts print as `alert:`
  lines, as the browser would show them. `-o` saves each body.
- **POST:** `-d DATA` POSTs DATA, form-encoded, to the next URL only.
- **Preset type:** `-y TYPE` loads the next URL only with its type
  preset to TYPE, as layout fetches a stylesheet (`-y text/css`).
- **Logins:** `-l USER:PASS` answers login prompts, at most three per
  load, for the URLs after it; `-l -` (the default) cancels them. Each
  prompt prints as a `login:` line.
- **Proxy:** `-x HOST:PORT` sends the URLs after it through that
  proxy (https in a CONNECT tunnel); `-x -` (the default) goes direct.
  modsrv is such a proxy: its replies to CONNECT try to set a cookie,
  which must be ignored, and `CONNECT auth.HOST:PORT` asks for the proxy
  login first.
- **TLS:** `-a FILE` trusts the certificates in FILE (DER or PEM) as well
  as the built-in roots, as the Mac's Trusted Certificates folder does; it
  can be given more than once, and a file with no certificate exits 2
  (check.sh passes the test CA). The random pool is filled from
  `/dev/urandom` at the start; `-n` empties it for the URLs after it, so
  https is refused as on a Mac with no entropy yet. `-P N` loads the
  next N URLs (at most 8) at once, as a page's images, and prints their
  lines sorted once all are in. `-T SECS` sets the
  clock certificate dates are checked against (seconds since 1970; `0`,
  the default, is the real time), for the URLs after it; a kept-open
  connection isn't checked again. A certificate error on a document
  gives the certificate error page as its body (status still negative,
  no alert); its token and fingerprint change every run, so the sum is
  taken with them as x's. `-k` in place of a URL follows the last
  page's "Load the page anyway" link (`about:tls-continue?none` if it
  had none).
- **Stop:** `-s BYTES` presses Stop on the next URL once that many body
  bytes are in.
- **Images:** `-i` loads the next URL as an image in a page is loaded.
- **Downloads:** a document the browser would save (an attachment, or a
  type it can't show) first prints a `save:` line: the name the Save
  dialog would offer (UTF-8), that name cut to 31 bytes, and the Finder
  type and creator (`cmd/macfe68k/dlname.c`).
- **Load modes:** `-m` applies to the URLs after it, until the next `-m`:
  `dont` is a link or Back, `normal` Reload, `super` shift-Reload.
- **History:** each load counts as a new session history entry, so a URL
  loaded twice in a row is the current page the second time, and the
  memory cache serves even a `no-cache` page to it, as for a redraw. Put
  another page between to test caching as a link would.
- **Preferences:** the defaults come from the same scripts the Mac build
  embeds (`modules/libpref/src`); `-p` overrides one (written as in a
  prefs file: `-p 'browser.cache.disk_cache_size=0'`).
- **Debugging:** `NETHOST_LOG=1` prints netlib's trace. It is a normal
  Linux program, so gdb, ASan and UBSan work on netlib directly. For a
  leak check, build it with ASan in its own folder and run the cases
  there: `cmake -S claude/hosttest -B /tmp/nhasan
  -DCMAKE_C_FLAGS="-fsanitize=address -g -O0"`, then
  `BUILD=/tmp/nhasan PORT=8051 claude/hosttest/check.sh`. The harness
  frees its own context at exit, so any leak report is netlib's. The
  diff also shows the View Source sums changed, as the port is in the
  page title; leave `PORT` unset (8011) for an exact match. Optimised builds (`-O1`, `-O2`, with or without ASan and
  UBSan) are warning-free too.
- **Build flags:** everything, the 1998 code included, builds with the
  Mac build's warning flags, warning-free; `check.sh` prints any warning.
  `-DANALYZE=ON` adds the analyzer here too, and must be clean.
- **Stress:** `-DSTRESS=ON` builds a nethost whose sockets would block
  on every third read or write and move 1 to 7 bytes otherwise, to test
  the TLS record pump and netlib's partial reads and writes. Run check.sh
  with it (`BUILD=/tmp/nhstress`): all should match but the `-s` (Stop)
  loads, which stop after fewer bytes.

What it can't show:
- **Anything the Mac does:** Open Transport timing, Mac file names (the
  cache uses `xp_file.c`'s Unix names), memory limits, drawing, the parser
  and layout (pages go to a byte-counting sink), images.
- **`XP_UNIX` code:** netlib's `XP_UNIX` code is built in. After the first
  DNS failure it shows a "hosts are unknown" warning the Mac never does.
- **Stubs that abort:** entry points in `unused.c` abort with their name.
  If a new case hits one, the load needs something the harness doesn't
  have.

A behaviour found with it is still confirmed on the Mac before a fix.

**csshost** (built and run by `check.sh` too) runs the CSS parser and
cascade (`lib/libstyle/css1*.c`, `stystack.c`, `stystruc.c`) over the
script `csscases.txt` and compares what each element gets with
`cssexpected.txt` (`check.sh -u` rewrites both expected files). The
script's commands are in `csshost.c`'s header: `@sheet`…`@end` adds a
sheet, `@file` serves an `@import`, `+ TAG .CLS #ID {DECLS}` pushes an
element and prints its properties, `-` pops it. Tokenizing, error
recovery, shorthands, specificity, `!important`, `@media` and matching
are tested here, under ASan/UBSan as for nethost
(`BUILD=/tmp/nhasan PORT=8051 claude/hosttest/check.sh`). Layout and
drawing are only in the guest.

**BearSSL** (`modules/bearssl`) builds in the harness as `hostbearssl`,
with `BR_64=0 BR_INT128=0 BR_UMUL128=0 BR_AES_X86NI=0 BR_SSE2=0
BR_RDRAND=0 BR_LE_UNALIGNED=0`, so Linux runs the same portable 32-bit
code as the 68k; and with `BR_USE_URANDOM=0 BR_USE_GETENTROPY=0
BR_USE_UNIX_TIME=0`, as on the Mac, it has no random source or clock of
its own. Its own tests aren't vendored; after changing its sources, run
upstream's from a BearSSL 7bea48e checkout (`test/`) against our `src/`
and `inc/`, with the first set of defines and
`-fsanitize=address,undefined`:
`test_crypto all` (about 3 minutes), `test_x509` (run from the checkout's
root, it reads `test/x509/`) and `test_math` (needs `-lgmp`; its one leak
report is GMP's random generator in the test itself). All must pass with
no sanitizer report.

**randhost** (built and run by `check.sh` too) checks the TLS random pool
(`network/ssl/tlsrand.c`) and its seed file, which it writes under a
temporary `$HOME`. It prints `randhost: all N checks passed` or each
failed check.

**charhost** (built and run by `check.sh` too) checks
`lib/libi18n/macroman.c`, which turns page text into Mac Roman and form
text back: UTF-8 errors as WHATWG says, every split of a block, the
stand-ins, both euro settings, windows-1252 and the UTF-8 sniff. It
prints `charhost: all N checks passed` or each failed check.

**markshost** (likewise) checks `cmd/macfe68k/bookmarks.c`, the bookmarks
file.

**pnghost** and **gifhost** (built and run by `check.sh` too) run
`ipng.c` over the vendored libpng, and `gif.c`, with the rest of libimg
stood in for. Each file is decoded whole and in 1-, 7- and 4096-byte
pieces, which must agree, and one line per file (size, frames, a CRC-32
of the RGB last drawn, or the error) is compared with
`pngexpected.txt` or `gifexpected.txt`. pnghost runs over `png/pngsuite`
(PngSuite) and `png/crashers` (libpng's); `claude/tools/pngref.c`
decodes PNGs with the system libpng to check against. gifhost runs over
`gif/`, made by `gif/mkgifs.py` (deferred-clear LZW, an animation with
transparency, disposal and an interlaced frame, and broken files); its
`il_emit_row` draws as `scale.c` does, transparent pixels reset to
white in erase mode, so its frames can be compared with
`convert x.gif -coalesce -depth 8 f_%d.rgba` (pixels transparent there
are white here). Run them in the ASan build (`/tmp/nhasan`, under nethost's
**Debugging** above) to catch memory errors in the decoders.

**parsehost** (likewise) feeds each page in `parse/` (made by
`parse/mkpages.py`) to the HTML parser, HTML and XHTML, in the same chunk
sizes, on a 256 KB stack, and prints the tag and byte counts, compared
with `parseexpected.txt`. `parsehost -p FILE` lists the tags of one page.

## Real sites, AppleBridge setup and DNS

- **Real sites:** record the site test list (`plan.md`, Testing) with
  the netscorch-webtest workflow (`gh workflow run webtest.yml -R
  nerdistmonk/netscorch-webtest -f url="URL ..."`; it also saves each
  HTTPS page's certificate chain) and replay to the emulator with its
  `replay.py REC.jsonl CADIR`, every recorded host in the guest's
  `:System Folder:Hosts` (read at boot) and the replay CA in Trusted
  Certificates.
- **DNS answers** can't be tested directly here: the sandbox intercepts
  all UDP to port 53, and the guest has no internet. What worked: run
  the emulator, test servers and AppleBridge in a private namespace
  (`unshare --net --mount`, loopback up, `/etc/resolv.conf` bind-mounted
  to `nameserver 127.0.0.1`), with `claude/tools/fakedns.py` on
  127.0.0.1:5353 and a throwaway emulator build whose libslirp takes
  its DNS port from `SLIRP_DNS_PORT` (`get_dns_addr_resolv_conf` in `slirp.c`; the change
  wasn't kept). Run every command that talks to the bridge through
  `nsenter`. The guest stops asking a DNS server that has failed it, so
  test a new failure on a fresh boot.
- **AppleBridge** (`LoetLuemmel/AppleBridge`, MIT; tried with 0.8d70): a
  daemon in the guest that takes commands from a host server over slirp.
  It reads files, lists folders and running apps, launches apps, takes
  guest screenshots and shuts the Mac down cleanly, all without stopping
  the emulator. It runs on a second system disk, so the plain one stays the
  baseline; running alongside it is also a test that NetScorch shares the
  machine. No AppleBridge code was changed. Setup:
  - Copy the system disk to `system7-ab.img`, and make `prefs-iici-ab`
    from `prefs-iici` with that disk plus a second line,
    `disk AppleBridgeKit.dmg` (from the release page).
  - Skip its `install_bridge.py`, which is written for a macOS host
    (launchd, a Mac emulator). Clone the repo and start the server by
    hand: `APPLEBRIDGE_HOST_IP=127.0.0.1 python3 host/host_server.py`
    (daemon port 9000, control port 9001, both on loopback).
  - Boot, open the AppleBridge Kit disk, run AppleBridgeInstaller,
    Install, Restart. The kit's `IP=10.0.2.2` is already slirp's host
    address; no network setup is needed in the guest.
  - Send commands with `python3 host/send_command.py <VERB>` (e.g.
    `MACSTATUS`, `LISTDIR:untitled:`, `READFILE:untitled:<file>`,
    `PROCLIST`, `LAUNCH:untitled:NetScorch`, `SHUTDOWN`). For a PNG
    screenshot, call `mcp.tools.mac_screenshot()` from the repo folder.
  - The test loop (from the AppleBridge folder). For netlib work, run
    `claude/hosttest/check.sh` first (see `claude/test.md`); it needs
    no emulator.
    1. `send_command.py QUIT:NSRC`, then `SHUTDOWN`; wait until the
       emulator process has exited.
    2. Install with `claude/tools/install.sh` (it copies the app onto
       `system7-ab.img` and checks the image with `fsck.hfs`).
    3. Boot with `DISPLAY=<the Xvfb display> basilisk68k --config
       prefs-ab-fast` (no CPU limit; `prefs-iici-big`, an uncapped IIci
       at 1366x768, for wide real pages, since some bugs show only
       zoomed; `prefs-ab` or `prefs-iici-ab` only for timings). Poll
       `LISTDIR:untitled:` until it answers (about 2 s after boot), then
       send `LAUNCH:untitled:NetScorch`.
    4. Drive it from Python with `claude/tools/ab.py`: `open_url(url)`
       loads a URL (a Get URL Apple Event) and returns at "Document:
       Done"; `goto(url)` types it into the address field instead.
       Also `reload()`, `click(x, y)`, `shot(png)` and
       `readfile("untitled:<file>")`. Use `runpages.py` for a batch of
       pages. A page is checked once per session, so an edited test page
       needs `reload()`. The other tools are listed in `claude/test.md`.

## Habits that save time

- **Which test first:** anything netlib does (HTTP, the cache, content
  codings, errors) is checked on Linux first with the host harness
  (below), in about a second. The emulator is for what only the Mac
  shows (drawing, the front end, Open Transport, memory) and for
  timings.
- **Screenshots and clicks:** the emulator window can open at a
  different place each run (the guest origin has been +320+133 and
  +320+153 on the X screen), so take a full shot and recalibrate before
  clicking by coordinate. The `view` tool may not see new files in
  `/tmp` and can show a stale image, so save shots under the session's
  `files/` folder with unique names, and delete them afterwards.
- **Keep tests short.** The user waits on every test, so a small change
  should take minutes to check, not hours. Use the harness, then
  `prefs-ab-fast`. Run the speed-limited settings (`prefs-ab`,
  `prefs-iici-ab`) only for a timing the user asked for. Before any
  test that will take more than about 5 minutes, say how long it will
  take, and use the fewest runs that answer the question (a 68 KB page
  takes about 285 s per load on the IIci; six of them cost 30 minutes
  on 18 Dec 2026 when two were enough). Wait for the bridge with
  `LISTDIR:untitled:` (the trailing colon matters; without it the
  answer is an error and the wait never ends).
- **Settings:** three prefs files, all outside the repo in `/root/work`,
  all with the AppleBridge disk and 64 MB.
  - `prefs-ab-fast`: the Quadra 650 with no CPU limit. **Use it for
    correctness tests.** AppleBridge answers about 2 s after boot, and
    NetScorch launches in a few seconds.
  - `prefs-ab`: the Quadra at its real speed (`cpulimit true`, `cpuspeed
    33`), for Quadra timings.
  - `prefs-iici-ab`: the IIci at its real speed, for timings on the
    minimum machine and a last check on 1-bit screens. It needs the 64 MB
    too: at 16 MB, NetScorch's 16 MB partition leaves the system too
    little memory, and Open Transport fails (`OTOpenEndpoint failed!`).

  Boot with `DISPLAY=:99 basilisk68k --config <file>` from `/root/work`
  (the binary is `/root/work/basilisk68k/build/release/basilisk68k`; it
  may not be on `PATH`). Start the AppleBridge host first with
  `python3 host_server.py` in `/root/work/AppleBridge/host`.
  On a new machine, make `prefs-ab` from `prefs-iici-ab` with `rom
  /root/work/Q650.rom`, `ramsize 67108864`, `modelid 30`, `cpu 4` and
  `cpuspeed 33`, and `prefs-ab-fast` from `prefs-ab` with `cpulimit
  false`. The title bar shows a limit (e.g. "CPU limit: 68040 33 MHz").
  Before 17 Dec 2026 `prefs-ab` had no limit, so older Quadra timings in
  these notes ran faster than a real Quadra.
- **Waiting:** poll for the state you want; never sleep a fixed time.
  Wait for the bridge with `LISTDIR:untitled:` in a loop, and for pages
  with `open_url`/`goto`/`wait_done`. Check many pages at once with `runpages.py`
  and its contact sheet.
- **Shutting down:** send `SHUTDOWN` with `send_command.py` while the
  AppleBridge host server is still running, wait for the emulator
  process to exit, and only then stop the host server and the test
  servers. Stopping the host first leaves no clean way to shut the
  guest down.
- **Typing after a dialog:** keys sent right after dismissing a dialog
  (e.g. `mac_key(key='return')`) are often lost. Wait a few seconds
  before `goto()`.

## Facts worth knowing

**The source**
- There is no `lib/libnet`; networking is `network/main`, `network/cache`,
  `network/protocol/*` and `network/cnvts`.
- The JavaScript engine has been removed (only headers remain in
  `js/src` and `modules/libhook`). `cmd/macfe68k/nojs.c` (the `LM_`, `ET_` and `HK_`
  entry points) and `network/main/mknojs.c` (PAC and the cookie filter)
  stand in for it; the host harness uses the same.
- Prefs files and the default prefs scripts are read by a small parser
  in `prefapi.c` (`pref_ReadScript`), not JavaScript. It takes calls to
  the pref functions with string, integer and boolean arguments
  (strings may be joined with `+`), `//` and `/* */` comments, and CR,
  LF or CRLF line ends; other statements are skipped. Integers are
  32-bit; a number with a fraction is ignored. A file with an error
  applies nothing. A broken user prefs file isn't overwritten, and once
  the first window is up an alert gives its error line
  (`PREF_UserPrefsError`, `check_prefs` in `browser.c`).
- `cvmime.c` isn't built, so `browser.c` registers the stream converters
  itself:
  - HTML and the parser;
  - each image type → `IL_NewStream`;
  - `FO_CACHE_AND_INTERNAL_IMAGE` → `NET_CacheConverter`, because libimg
    fetches images through the cache.
- `laybuiltin.c` is for a different product (SHACK) and isn't built. C++
  files are untried.

**Building**
- Flags are `-m68020 -msoft-float`. Plain `-m68020` emits 68881 FPU code,
  but the toolchain's libm is soft-float, so maths results come out wrong.
- The product defines (from `build/mac/NSCrossProductDefines.h`) are in
  `cmd/macfe68k/compat/prefix68k.h`, which is force-included for client
  code but not NSPR. It includes `<OpenTransport.h>` first because of a
  `SIGHUP` clash with newlib.
- The app links the libraries with `--whole-archive`; without it the list
  of unresolved symbols is meaningless.
- `-DDEBUG` is on, so `XP_ASSERT` is live.
- The original `include/cdefs.h` checked only `__GNUC_MINOR__ < 5`, so
  under GCC 16.0 it defined `__attribute__` away. Retro68's `pascal` is an
  attribute, so
  every Toolbox trap used the C calling convention and corrupted the stack
  (type 3 crashes). This is fixed in the tree.
- Retro68's C library stubs out most POSIX file calls: `stat`, `fstat`,
  `unlink`, `rename` and `mkdir` return -1 without setting errno, and
  `rmdir` is missing. `open` acts only on `O_CREAT` and `O_TRUNC` and opens
  every file read-write, so a second open of an open file fails.
  `cmd/macfe68k/posix68k.c` supplies `stat`, `unlink`, `remove`, `rename`,
  `mkdir`, `rmdir` and `mkstemp` over the File Manager, plus `_open_r`
  (honours the access mode and `O_EXCL`, sets errno). Retro68's `_open_r`
  shares an object with `_read_r`, `_write_r` and the rest, so ours is
  `__wrap__open_r`, linked with `-Wl,--wrap=_open_r`.
- `compat/fcntl.h` replaces newlib's because newlib's `O_NONBLOCK` macros
  break Open Transport's enum; keep its values equal to newlib's.
- `cmd/macfe68k/malloc68k.c` defines every entry point of Retro68's
  `malloc.c` (`malloc`, `free`, `realloc`, `calloc` and their `_r` forms),
  so Retro68's `malloc` never links. Every block has a 4-byte owner word in
  front, so never `DisposePtr` a `malloc` block or `free` a `NewPtr` one.
  Adding `memalign` or another allocator call would pull Retro68's back in
  and fail with duplicate symbols.
- To profile allocations, link a wrapper with
  `-Wl,--wrap=malloc,--wrap=free,...`; `__real_malloc` is then ours.

**The engine**
- Set the `XP_App*` globals before the first HTTP request. Netlib asserts
  `XP_AppCodeName`.
- Netlib calls the global `FE_Alert`/`FE_Confirm`, not the context's
  function table. `fedlgs68k.c` forwards them to `cx->funcs`.
- `XP_GetString` takes an `int` id. Declaring it `int16`, as stubfe did,
  reads the wrong half of the argument on the big-endian 68k.
- `ET_SendEvent` (`nojs.c`) runs form event closures at once, as
  Netscape did with JavaScript off.
- Drawing goes through the context's `ContextFuncs` table. `cmd/stubfe`
  supplies most entries, and `stubfe_extra.c` adds the handlers stubfe lacks.
- No compositor is used. Layout draws images only on repaint, and fills
  cell `BGCOLOR` through `EraseBackground`. It draws a cell's contents
  before calling `DisplayCell`, so `DisplayCell` draws only the border.
- libimg starts each image in its source colorspace. `_IMGCB_NewPixmap`
  switches it to the display's 16-bit colorspace before the converter is
  chosen.
- Netlib tracing (`TRACEMSG`) goes through `net_Trace` in
  `network/main/mktrace.c`.

**The Mac side**
- Windows must be `NewCWindow`. A plain `NewWindow` port maps
  `RGBForeColor` to the eight QuickDraw colours.
- QuickDraw italic leans past its advance width, so `qdfe.c` adds the
  overhang to the end of italic runs.
- 68k Toolbox completion routines get their arguments in registers, with
  an unknown A5, so they need an asm entry stub. See `macio.c`
  (`AsyncIOCompletion`) and `macthr.c` (the Time Manager).
- The app must call `CloseOpenTransport` itself before quitting. NSPR's
  `ExitToShellPatch` no longer does it, because at quit time the 68k ASLM
  glue is gone and the call hangs.
- `NSFindSymbol` always fails, because there is no Code Fragment Manager
  on 68k.
- To check a Toolbox call, disassemble with `m68k-apple-macos-objdump -d`:
  a Pascal trap that returns a value must reserve a stack slot for the result.
- Message text from Netscape breaks lines with LF; Mac dialog text breaks on CR.
