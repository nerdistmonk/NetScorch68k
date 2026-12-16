# NetScorch master plan

## What NetScorch is

A web browser for 68k Macs running System 7, built from Netscape's June 1998
client source with Retro68 GCC. It reaches today's web on its own, including
HTTPS, with no proxy or helper computer.

## Version 1.0 is done when

- It runs on the target machines below and browses for an hour without
  crashing or running out of memory.
- It loads every site on the test list (see Testing): HTTP and HTTPS, with
  the certificate checked.
- It has the basics people expect: Back/Forward, Stop, a status line, a
  resizable window, history, bookmarks, saved preferences, forms and logins
  (cookies), and readable text on UTF-8 pages.
- It ships as a downloadable app with a Read Me.

Not in 1.0: mail, news, the editor and Java (none are in this source), and
plugins.

## Target machines

- System 7.6 or later, with Open Transport. Earlier systems are out: 7.6.1
  is the only system we have, and getting Open Transport onto an older one
  isn't worth the work.
- Minimum: a Mac IIci (68030, 25 MHz). Tested only in Basilisk68k's IIci
  setting (there is no real machine).
- Reference: a Quadra 650 (68040, 33 MHz).
- Basilisk68k's speed limit matches both, so emulator timings count.
- Memory budget: to be set once we measure it (milestone 1).

## How it fits together

- **The app** (`cmd/macfe68k/browser.c`): window, menus, event loop, dialogs.
- **The front end** (`cmd/macfe68k`): QuickDraw drawing of layout's
  elements (`qdfe.c`), images (`qdimg.c`), and the glue the engine expects
  from a Mac front end.
- **Netscape's engine**, used as is where possible: parser, layout, style,
  netlib (HTTP, cache, cookies), the image library, JavaScript, prefs.
- **NSPR**: threads, files, and sockets over Open Transport.
- **TLS** (to add): BearSSL under netlib's HTTPS hooks. Netscape's own
  security code isn't in this source; the free build has only stubs.

**Look in the 1998 source before writing engine code.** The repo holds only
files that are compiled, so a missing file may just have been trimmed out.
The original drop is not in the repo: ask the user to upload
`mozilla-19980603.sit.bin` each session (it lands under
`~/.copilot/uploads`), unpack it with `unar`, and convert its CR line
endings with `tr '\r' '\n'`. Restore an original file unchanged in its own
commit before fixing it.

## Milestones

Each milestone ends with its exit test passing in the emulator.

**Where we are:** milestone 1. Done: the platform layer, history and
global history (with real dates), prefs, refused connections, the status
line and Stop, the toolbar and address field, Back/Forward, the resizable
window, the disk cache, `BACKGROUND` images and image icons, Apple Events
and `file:` folder listings. Left: table cellspacing colour, the app's
memory size, and sharing the CPU during the first page load. Setting up
a fresh machine is in `claude/test.md`; the AppleBridge test loop is
under Testing below.

### 0. Foundation (done)

- The whole engine builds for the 68020 and runs on System 7.
- HTTP over NSPR and Open Transport.
- Page window with scrolling; File and Go menus; Back.
- Text and styles, colours, rules, lists, tables and borders, all form
  controls, links, GIF and JPEG images with transparency.
- Netscape's alerts and confirm dialogs.
- Failed internal checks show an alert and carry on.

### 1. A browser you can use on plain HTTP

- Tested with `testpages/m1.html`: body `BGCOLOR`, animated GIFs, images in
  tables, form submit and looping animations now work (an animation loops
  by re-reading the GIF from the memory cache, which the default prefs
  size at 1 MB). Still open from that test:
  - Table and cell `BGCOLOR` is only painted on a repaint (scroll,
    uncover), not on the first draw.
  - Return in a form's only text field doesn't submit it.
- Platform layer, before anything writes files:
  - File calls: done. `compat/fcntl.h` matches newlib; `posix68k.c`
    replaces Retro68's stubbed `stat`, `unlink`, `rename`, `mkdir` and
    `rmdir`, and `mkstemp` no longer relies on `O_EXCL`. Its `_open_r`
    replaces Retro68's, which opened every file read-write (so locked
    files and a second open of an open file failed), ignored `O_EXCL` and
    never set errno.
  - dbm's `open_temp`: closed, no change. It is unreachable in practice.
    It runs only for an in-memory database (`dbopen` with no file name)
    whose pages spill to disk. Nothing calls `hcreate` or `dbm_open`, and
    the 9 `dbopen` callers (glhist.c, mkcache.c, mkextcac.c) pass a file
    name. The one way in is glhist.c's three
    `dbopen(WH_FileName("", xpGlobalHistory), ...)` calls, which don't
    check for NULL; `WH_FileName` returns NULL only if the `strdup` of the
    name runs out of memory. If it ever runs: it deletes its temp file
    while open (Unix style), which Mac OS refuses, so `_hash...` files
    would be left behind, and it passes `mkstemp` a static template that
    the first call overwrites, so a second call would fail.
  - History and cache index file names: fixed. `xp_FileName`
    (`xpfile68k.c`) ignored the file type, so the name for
    `xpGlobalHistory` and `xpCacheFAT` was `":"`, the app's folder, and
    `_open_r` refused it with `EISDIR`; history never opened. They are now
    "Global History" and "CCache log" (the Mac front end's names) in the
    app's folder. The app syncs and closes the history database at quit
    (`GH_SaveGlobalHistory`, `GH_FreeGlobalHistory`), since it doesn't call
    `NET_ShutdownNetLib`. Checked in the emulator: the file is created,
    reads back with dbm on the host, and is reopened and updated on the
    next launch. Still open:
    - Only images reached history: netlib records a URL in
      `NET_CacheConverter`, which pages skipped. Pages now load with
      `FO_CACHE_AND_PRESENT` (history list item), so they go through it;
      not yet checked in the history file.
    - History is written only at quit, or when it outgrows its 64 KB
      buffer pool. A crash after such a spill leaves a file with no valid
      header, which `glhist.c` neither opens nor deletes.
    - The cache index opens only once the disk cache size is above 0, and
      nothing closes it at quit yet. Part of the disk cache item (done).
  - Allocator: done. Netscape's Mac allocator isn't in the drop, and
    Retro68's `malloc` is a bare `NewPtr`, which took about 36 s of a
    200 s browsing session on the IIci. `malloc68k.c` puts blocks of up to
    256 bytes in 2 KB pages (same session: about 1 s), and when the heap is
    full it calls the cache flushers registered with Netscape's
    `InstallMemoryCacheFlusher` (browser.c: image cache, then memory
    cache) and retries.
  - `TCP_NODELAY` check: done. `prmapopt.c` skips it for `XP_MAC` (Open
    Transport makes it an enum, not a macro). Nothing in the browser sets
    `TCP_NODELAY` (mkconect.c only sets Nonblocking, which never reaches
    Open Transport), so the option itself has no caller to test.
- Status line with loading progress; Stop (Command-.) (done).
  - A 15-pixel strip under the page and scroll bar, in Geneva 9. It shows
    netlib's `Progress` messages, then `XP_ProgressText` byte counts from
    `GraphProgress`, totalled over all of a load's connections the way
    macfe's `CNSContext` does it. `AllConnectionsComplete` shows
    "Document: Done", or "Transfer interrupted" after Command-.
    (macfe always says Done, which wrongly suggests the page is complete).
  - Command-. calls `NET_InterruptWindow` while there are connections.
    Tested with a server that trickles out 13K: progress updates, and Stop
    breaks the connection.
  - A stopped load that has already replaced the page now keeps its
    history entry. Before, Back skipped it. A load that fails or stops
    before layout starts never makes an entry.
- Toolbar and address field (done). Netscape's own Mac interface
  (`cmd/macfe`) can't be used: it is C++ on Metrowerks PowerPlant, which
  isn't in the drop and wouldn't build with GCC. So this is new Toolbox
  code in `browser.c`, like the rest of the window.
  - A 26-pixel row above the page: Back, Forward, Reload and Stop as 22x22
    picture buttons with no text, then the Location field. The 16x16 icons
    (`toolbar.r`, ics#/ics4/ics8 130-133) are drawn after Communicator's
    32x32 toolbar art, which has no small sizes. Disabled and pressed looks
    are System 7's icon transforms; they read fine on the IIci's 1-bit
    screen.
  - Back and Forward are enabled when there is somewhere to go, Reload
    with a page, Stop while there are connections.
  - The field is a TextEdit record in Geneva 10. Each new document puts its
    URL there; Return or Enter loads the text (http:// is added when there
    is no scheme), as does Open Location. Clicking the page or a form field
    moves the focus out of it, as does Return. A click that focuses the
    field selects the whole URL; clicks once it has the focus place the
    cursor. No Edit menu yet, so no clipboard.
  - Fixed while testing: the status strip read the port rect before
    switching to chrome coordinates, so with the page origin set it drew
    over the page 26 pixels up.
  - Open issue: a host name that starts with "." (".0.2.2") trips an
    NSPR assertion in `macsockotpt.c:1414`; it is not toolbar-specific.
- Resizable window with a grow box; reflow on resize (done).
  - Reflow is Netscape's resize-reload: the page is reloaded from the cache
    with `NET_RESIZE_RELOAD`, keeping the scroll position and form text.
    The in-place relayout (`lib/layout/layrelay.c`) was not used: it is
    from late 1997, nothing calls it, and it was likely never shipped.
  - Only a width change reloads, once on mouse-up; a height change just
    redraws. The minimum size is 220×120. The zoom box toggles between the
    Window Manager's standard state (the screen) and the user's size, and
    resizes the same way.
  - Fixed in `lib/libparse/pa_parse.c`: a resize-reload holds the parser's
    data until JavaScript's unload event is done. With JavaScript off the
    callback came at once but never released the hold, so the page never
    appeared. `pa_unload_complete` now releases it.
- Back and Forward; a history list in the Go menu (done).
  - Built on Netscape's session history (`lib/libmisc/shist.c`), which
    was compiled but never set up. Each new document becomes an entry in
    `FE_LayoutNewDocument`; following a link from the middle of the list
    drops the Forward entries; Reload and failed loads leave it alone.
  - Going back to a page restores where it was scrolled to (the element at
    the top of the view is saved before leaving) and what was typed into
    its form, as Navigator does.
  - Form contents come back only when the page comes from the cache, so
    pages now load through the memory cache (`FO_CACHE_AND_PRESENT`, 1 MB
    by default) as in Netscape; before, only images did. Going back no
    longer refetches the page.
  - Go menu: Back (Command-[), Forward (Command-]), then the last 15 pages
    by title, the current one checked.
  - Fixed while testing: a restored position left the page above it blank
    (layout holds back drawing until it gets there and leaves the repaint
    to the compositor, which we don't have), and since the toolbar, clicks
    in the page were 26 pixels off, so links and form fields missed when
    the Location field didn't have the focus.
  - Reload keeps the scroll position, as Navigator does.
- Prefs: load the defaults, save the user's own (done).
  - Defaults: `prefs68k.c` replaces macpref.cp's loader. Of the 7 scripts
    the Mac browser-only build loaded, 5 (initpref, all, security,
    configr, macprefsNav; from the drop, now in `modules/libpref/src`)
    become 'TEXT' resources 3000-3018, made at build time by
    `prefjs.cmake`, and are evaluated in macpref.cp's order. mailnews.js
    and editor.js are left out: the app has neither, and the only compiled
    readers of their prefs are `#if 0`, under `MOZ_MAIL_NEWS`, or fall back
    to the same values (mkutils.c's citation style; quoted text just loses
    an explicit black `FONT COLOR`). `browser.c` made the disk cache
    default 0 (all.js asks for 7.5 MB) until the disk cache item. Adds
    about 33 KB to the app.
  - Launch cost: `PREF_Init` takes 584 ticks (9.7 s) on the IIci (933
    with all 7). Per script, in ticks: initpref 22, all 199, security 77,
    configr 72, macprefsNav 178 (mailnews was 196, editor 148); JS
    start-up is the rest.
  - Launch error -192 (resNotFound): fixed in the build. The Finder
    refuses an app if any resource's data (or the map) starts at an odd
    offset in the fork. Retro68's Rez doesn't pad resource data
    (`Resources::writeFork` in `ResourceFiles/ResourceFork.cc`), so one
    odd-length resource leaves every one after it odd. The odd lengths
    come from the linker's `RELA` data, which changes with the code, and
    the pref scripts. `rsrcpad.c`, built with the host's gcc, adds a zero
    byte to each odd-length resource in `NetScorch.code.bin` after linking
    (`RELA` lists end in zero terminators, so `relocate.c` ignores it), and
    `prefjs.cmake` pads odd scripts with a newline, so Rez's packing stays
    even and all its copies (.bin, .dsk, .APPL, .ad) agree. `rsrcpad
    --check` then fails the build if anything in `NetScorch.bin` is odd.
    (The first fix only made the map even; it launched until a build had
    odd resources before an even map.) Verified on the IIci.
  - Saving: `PREF_Init` reads, and `PREF_SavePrefFile` at quit writes,
    `NetScorch Preferences` in the app's folder (Netscape's user prefs
    format, `user_pref` lines). `javascript.enabled` false is always in it,
    since `browser.c` sets it. Checked in the emulator: written at quit, and
    a pref added to the file by hand survives a launch and quit.
- Refused connections: fixed. With the start page's server down, the
  app hung and took the system with it. Found with gdb: the main thread
  was in `NET_FinishConnect`'s `PR_Poll(..., NO_TIMEOUT)`, spinning in
  `_MD_poll`. `NET_PollSockets`'s earlier poll had already taken the
  T_DISCONNECT: `GetState` (macsockotpt.c) consumed it with
  `OTRcvDisconnect` and reported EXCEPT once, so the second poll found an
  idle endpoint with nothing pending and never returned. Now, while the
  endpoint is still connecting (T_OUTCON), `GetState` reports EXCEPT and
  leaves the event pending, and `_MD_mac_get_nonblocking_connect_error`
  takes it and returns the reason (ECONNREFUSED). Connected sockets are
  unchanged. Checked in the emulator: the "connection refused" alert at
  launch and again later in the session, and normal pages still load.
- Disk cache (done).
  - Netscape's own (`network/cache/mkcache.c`, Berkeley DB index) at
    all.js's 7.5 MB, checked once per session (If-Modified-Since). As in
    the Mac front end, the files ("cache" + ticks) and the index
    ("CCache log") are in a "Cache ƒ" folder, here in the app's folder,
    which `fe68k_MakeCacheFolder` creates at launch. At quit the app
    deletes files the index doesn't list and closes the index
    (`NET_CleanupCacheDirectory`, `NET_CleanupCache`), as the Mac front
    end did before `NET_ShutdownNetLib`.
  - Fixed: entries never matched in a later session. The index format
    stores every number as 4 bytes, but GCC's `time_t` is 8 (CodeWarrior's
    was 4); `COPY_INT32` copied the high half (0) and the field offsets
    assumed `sizeof(time_t)`. Every entry read back as never accessed with
    no Last-Modified, so it was fetched again with no If-Modified-Since.
    Times are now stored as 4 bytes (`extcache.c`, `extcache.h`).
  - Checked in the emulator over two sessions: the second sent
    If-Modified-Since for the page and its images, got 304s and drew from
    disk; no duplicate files.
  - Fixed the same `time_t` bug in global history (`lib/libmisc/glhist.c`,
    the "Global History" file): every visit date was saved as 0. Its
    dates are now `int32` (with `time_t` temporaries for `ctime` and
    `localtime`, and for `gh_HistEntry`'s fields). Also fixed Netscape's
    own big-endian bug there: a revisit copied first-visited from the old
    record with the byte-swapping `COPY_INT32`, reversing it; that copy
    is now a plain `XP_MEMCPY`. Checked over two sessions: real dates,
    first-visited kept, count goes up.
- Tables: cellspacing gaps show the page colour, not the table's.
- Images (done): `BACKGROUND` images, broken-image and placeholder icons.
  - Icons for images that can't be shown: done. They are Netscape's 1998
    'cicn's 317-320 (delayed, not found, broken, insecure; NPL), at
    300 + the icon number as in its Mac front end (`imgicons.r`,
    `qdimg.c`); an embed gets the broken icon. Icons the browser doesn't
    use (news, editor, security advisor) draw nothing but get 16x16, never
    0x0: layout blocks on a 0x0 image until it has a size, which is how the
    folder listing stopped after its first entry. Checked with
    `testpages/broken.html`: missing images (no size, ALT, 40x30)
    each show the broken icon and the page lays out to the end (before the
    fix it also finished, with blank space). Folder listings unchanged.
    Delayed (images off) and insecure (HTTPS) not yet seen.
  - Placeholders: done. A failed image is drawn as Netscape draws it: the
    icon, the ALT text beside it and a raised frame, where they fit (a
    40x30 image is too small for the 32x32 icon, so it gets only the
    frame). Layout drew these only with a compositor (`lo_ImageDelayed`);
    `lo_DisplayIcon` (laylayer.c) now picks the placeholder or the bare
    icon on both paths. The front end gained `GetTextFrame` (the stub left
    the frame unset, so ALT text was skipped) and draws LO_BEVEL raised.
    An image with WIDTH and HEIGHT that is already on screen when it fails
    stayed blank until a repaint (confirmed by hiding and showing the
    app); `lo_internal_image` now redraws it, using LO_ELE_DRAWN, which
    the non-compositor display functions now set on images. Checked with
    `testpages/broken.html` (four cases) and `m1.html` (images and the
    animation unchanged).
  - `BACKGROUND` images: done. Layout only drew backdrops in compositor
    layers and dropped the URL otherwise. Now, with no compositor, the top
    state keeps the BODY backdrop (`lo_set_doc_backdrop`, layimage.c) and
    each cell keeps its own (`cell_bg_image`, loaded where the cell's
    background layer would be made, freed with the cell). The front end
    tiles the page's from the document origin wherever it paints the page
    colour (`paint_page`, qdfe.c, via `LO_GetDocBackdrop`); `laydisp.c`
    tiles a cell's from its corner after its BGCOLOR. Both draw only once
    the image has fully loaded, then one coalesced redraw of the visible
    page runs from a timeout (never inside the image library or layout);
    an animated backdrop shows its first frame. CSS tile modes are honoured.
    Checked with `testpages/bg.html` (body; scrolling keeps the tiles
    aligned), `bgcell.html` (cell, GIF over BGCOLOR, inherited from table,
    row overriding table) and `bgmiss.html` (404s: colours only, no
    icons); `m1.html` unchanged.
- Measure memory use and set the app's memory size. (AppleBridge's
  PROCLIST, with the start page loaded: 8,404,992-byte partition, 5,191,624
  bytes used.)
- Share the CPU: background apps get no time while `PREF_Init` runs at
  launch (about 10 s on the IIci) or while one of Netscape's alerts is up.
  Found with AppleBridge, whose daemon missed its heartbeats from about
  14 s after launch and stayed disconnected until the refused-connection
  alert was dismissed.
  - Alerts: done. With a NULL filter, Alert and ModalDialog ignore updates
    for other windows. A damaged browser window kept returning its update
    event, so no null events came and the Process Manager never switched
    (confirmed in gdb: the window's update region was non-empty while the
    alert was up). `modal_filter` in `browser.c` saves that damage, clears
    it, and passes everything else to the standard filter. `modal_done`
    invalidates the saved damage afterwards, so the page isn't drawn from
    inside netlib. Verified with the ping probe: the daemon stayed connected
    with the alert up for a minute, and Return/Esc still work.
  - Launch: done. Almost all of the ~10 s is `PREF_Init` compiling and
    running the pref scripts (325 + 220 ticks), each in one JS call; the
    JS branch callback never fires there (the scripts have no loops).
    `prefs68k.c` now evaluates each script in ~1 KB pieces, split at
    top-level line ends, and `fe68k_Yield()` (`fetimer68k.c`: an empty-mask
    `WaitNextEvent`, at most every 6 ticks) runs between pieces. The
    longest piece takes 0.9 s. Verified with the ping probe: the daemon
    stays connected through launch.
  - First page load: still open. One `NET_PollSockets` call can take ~3 s
    on the test page (pings stall ~8 s in all), because netlib runs layout
    (text measuring) and GIF/JPEG decoding inside `net_pull_http_data`.
    Confirmed by gdb sampling; OT waits are not involved.
- Apple Events: handle at least the required ones (Open Application, Open
  Documents, Print Documents, Quit Application).
  - Done: the SIZE resource is high-level-event aware and `browser.c`
    handles Open Application (loads the home page, which no longer loads
    unasked at startup), Open Documents (loads the first document as a
    `file:` URL; there is one window) and Quit Application (the normal
    quit path). Print Documents has no handler, as there is no printing,
    so it answers errAEEventNotHandled. Each name in the path is escaped
    with `NET_Escape`; a name containing `/` would still map to the wrong
    path.
  - Creator code `NSRC` (not in the Type/Creator Database 3.1 of 1997;
    Netscape's `MOSS` would clash with a real Navigator). `bundle.r` has
    the owner resource, a BNDL and FREFs for the app and `TEXT` files.
    Rez can't set Finder flags, so `rsrcpad --bundle` sets the bundle bit;
    Rez also leaves the 7-byte FREFs at odd offsets, so the finished app
    is padded again.
  - Verified in the emulator: AppleBridge `QUIT:NSRC` quits cleanly
    (prefs and history written); `LAUNCH:` with a document opens it,
    including `Test #1:a%b ™.html`; an `odoc` sent to the running app
    switches pages; the Finder opens a `TEXT`/`NSRC` document by
    launching NetScorch; dropping a text file on the app icon opens it.
  - The drop only works with icons: without an ICN# for each FREF the
    Finder doesn't record the `TEXT` FREF (tested: the drop moved the file
    instead).
  - Icons: the document icon is Netscape's 1998 HTML file icon (ID 129,
    all six sizes and depths), used under the NPL, with the square
    Netscape had blacked out (its "N" badge) erased. The app icon is
    still a placeholder: both 1998 app icons are out. The lighthouse is
    excluded by NPL section III, and the ship's wheel was Navigator's
    emblem (the marks are now AOL's). A new app icon has to be drawn.
  - AppleBridge's `LAUNCH:` with a document does nothing if the app is
    already running (the Process Manager ignores launch parameters then);
    use `mac_send_apple_event` to reach a running app.
  - `file:` URLs: done, needed for Open Documents. Netscape's own
    `network/protocol/file/mkfile.c` and `mkfile.h`, which the restructure
    had left out, are back unchanged. `fe68k.c` registers the protocol,
    `xpfile68k.c` adds `FE_FileType`, and `start_engine` registers the
    directory index converter. URLs look like `file:///untitled/plain.html`.
    Verified in the emulator: local pages and a folder listing load.
  - Folder listings stopped after the first entry: the `internal-gopher-*`
    icons got a 0x0 size, layout blocked on the next one, and nothing came
    to unblock it (confirmed with a trace). `qdimg.c` now gives the gopher
    icons 16x16 and draws them with the system's generic folder and
    document icons (`PlotIconID`). No icon gets 0x0 now (see Images).
  - Lines in `<PRE>` could land almost a row too low when their newline
    came in the next chunk of the document. The newline gets a new text
    block, whose ascent was never set, and the flush placed the text by
    it (trace: ascent 0, measured 11). `lo_LayoutPreformattedText`
    (`laytext.c`) now sets the block's ascent and descent before the
    line-break flush, as the text-append path does. Verified with a test
    server that sends the listing in its original pieces.
  - Two `mkfile.c` bugs found by reading, fixed without a runtime repro
    (hard to trigger): `net_IdxConvComplete` tested `path != '\0'` and
    then read `path[-1]` for an empty path; it now checks the length and
    still prints the heading. `NET_HTTPIndexFormatToHTMLConverter` went on
    using the stream after freeing it when the parser failed to start; it
    now returns NULL.
  - Open: `text/plain` files have no converter, so a dropped `.txt` would
    fail with MK_UNABLE_TO_CONVERT.
  - Fixed: the heading and window title of a listing for a folder whose
    name has a space were garbled ("System" + Apple logo + "lder").
    NET_PrintDirectory (mkfsort.c) passed the URL to PR_snprintf as the
    format string, so `%20` was eaten and `%Fo` later unescaped to 0xF0.
    It now uses `"%s"`. A scan of every compiled source for other
    non-literal printf formats found only constants, resource strings and
    the intended LDAP URL templates in dirprefs.c.

**Exit test:** browse the local test pages and the plain-HTTP retro sites
(see Testing) for an hour on the IIci setting with no crash.

### 2. HTTPS without a proxy

elinks68k (nerdistmonk/elinks68k) already does this on the same machines,
so we follow it.

- **Library:** BearSSL (MIT), as vendored in elinks68k's
  `third_party/bearssl`. TLS 1.2 at most; TLS 1.3-only servers fail.
- **Speed, measured by elinks68k** with the emulator's speed limit on: an
  HTTPS connection with the full certificate chain checked takes about 30 s
  on a IIci and 10 s on a Quadra 650. Session resumption and connection
  reuse are the ways to cut that.
- **Netlib:** plug BearSSL into the HTTPS path in place of the security
  stubs, with a non-blocking record pump on NSPR sockets. Server name
  indication (SNI) on.
- **Certificates:** the standard root certificate bundle (curl's extract),
  turned into a C file with BearSSL's `brssl ta`, plus an optional
  user-trusted CA file. Check names and dates. A failed check shows a clear
  error page, with a choice to load anyway.
- **Random numbers:** a pool fed by `Microseconds`, `TickCount`, mouse, key
  and network timing, saved as a seed file in the prefs folder between runs.
  With too little entropy, refuse TLS rather than guess.
- **Time:** build BearSSL with `BR_USE_UNIX_TIME`; newlib's `time()` is UTC.
- **Build pitfall found by elinks68k:** BearSSL must not be built as
  position-independent code on the Mac (68k PIC crashes).
- A padlock or "Secure" mark in the window.
- **Licence:** elinks68k's glue code is GPL and can't go into this NPL
  source. We copy BearSSL and the approach, and write our own glue.

**Exit test:** as elinks68k's: a test CA with servers for a good
certificate, a wrong name, an expired one and a self-signed one (an OT
`Hosts` file maps the name to the host). The good one loads; the others are
refused; real HTTPS sites on the test list load.

### 3. The modern web, readably

- UTF-8 and Latin-1 pages convert to Mac Roman, with sensible fallbacks
  for characters Mac Roman lacks. Almost every site today is UTF-8.
- HTTP details today's servers expect: `Host` header, a sensible
  `User-Agent`, redirects, chunked transfer, no compression advertised.
- Cookies, so logins work.
- Form gaps: sideways scrolling in text fields, full editing in password
  fields, Tab between fields, Return to submit, `FILE` uploads, list
  drag-select, greyed-out disabled controls.
- Frames (`FRAMESET`).
- Bookmarks menu.

**Exit test:** log in to a site on the test list and read UTF-8 articles
with correct punctuation.

### 4. JavaScript

- Start the JavaScript runtime (mocha) and turn `javascript.enabled` on.
- Scripts that fail must not crash or hang the browser; limit run time.

**Exit test:** the JavaScript pages on the test list work, and a page with a
runaway script can be stopped.

**Then, upgrade path** (in order, each step only once the previous one works):

1. **SpiderMonkey 1.5 engine.** Our `js/src` (JavaScript 1.3) is its direct
   ancestor. 1.5 implements ECMAScript 3: `try`/`catch`/`throw`, Perl-style
   regular expressions, proper `Error` objects and standard `Array` methods.
   Its C API is mostly the same `JS_*` API libmocha calls (about 1,050 calls
   in 25 files), so the glue needs adjusting, not rewriting. Source: the
   Mozilla Suite 1.x era or Classilla trees.
2. **`document.getElementById`** in libmocha. Layout must record each
   element's `id`; today it tracks only names, anchors and layers.
3. **`addEventListener`**, mapped onto the existing `onclick`/`onload`
   handler slots.

Not planned: ES5/ES6 syntax (`let`, arrow functions, classes, promises),
`innerHTML` or a full element tree, or swapping in QuickJS. Each means a new
engine or a new DOM, and elinks68k shows QuickJS with libdom is too slow and
too large for a IIci (233 s for one scripted page, 32 MB asked for). A small
`JSON` object written in JavaScript is a possible add-on.

### 5. Release 1.0

- Memory and speed tuning on the IIci setting.
- About box, credits and licence notices (NPL, BearSSL's MIT licence).
- A Read Me: requirements, installing, known limits.
- Packaging as a downloadable app; version numbering.

**Exit test:** a fresh System 7.6 install, the downloaded app, and the full
test list.

## Testing

- `claude/test.md`: emulator setup, build, run and debugging.
- `claude/testpages/`: local pages for each feature, served to the emulator.
- **Real sites before HTTPS:** almost the whole web needs HTTPS, so until
  milestone 2 is done the only real sites are plain-HTTP ones made for old
  browsers: frogfind.com, 68k.news, wiby.me and theoldnet.com (not yet
  checked to still answer on plain HTTP).
- **The site test list** (to write after milestone 2): real HTTPS sites,
  mostly text-heavy (e.g. Wikipedia's mobile pages), chosen to cover tables,
  forms, logins, images and JavaScript, plus bad-certificate test sites.
- Every fix is confirmed in the emulator before and after.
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
  - The test loop (from the AppleBridge folder):
    1. `send_command.py QUIT:NSRC`, then `SHUTDOWN`; wait until the
       emulator process has exited.
    2. Install with `claude/tools/install.sh` (it copies the app onto
       `system7-ab.img` and checks the image with `fsck.hfs`).
    3. Boot with `DISPLAY=:99 basilisk68k --config prefs-iici-ab`. When
       `LISTDIR:untitled:` answers, send `LAUNCH:untitled:NetScorch` and
       wait about 45 s.
    4. Drive it from Python with `claude/tools/ab.py`: `goto(url)` types a
       URL into the address field, `reload()`, `click(x, y)`, `shot(png)`
       and `readfile("untitled:<file>")`. A page is checked once per
       session, so an edited test page needs `reload()`. The other tools
       are listed in `claude/test.md`.
  - If the daemon drops off, the server blames the network routing and
    suggests another address. Ignore that here: so far it has meant a
    guest app (NetScorch) was hogging the CPU.

## Risks

- **HTTPS speed.** About 30 s per new connection on a IIci (elinks68k's
  measurement). A page with images on several hosts multiplies that;
  session resumption and connection reuse are essential, not optional.
- **TLS 1.3-only servers** can't be reached with BearSSL. They are few, so
  this may never matter; act only if the site test list shows real failures.
  If it does: add picotls (MIT) for TLS 1.3 only, with BearSSL's primitives
  as its crypto (AES-GCM, ChaCha20-Poly1305, SHA-256/384 for HKDF, X25519,
  P-256, ECDSA, X.509 chain checks). Try 1.3 first, fall back to BearSSL's
  TLS 1.2. Check that our BearSSL has RSA-PSS, which TLS 1.3 requires.
  Rejected: Mbed TLS (much larger, unproven on 68k) and a home-made TLS 1.3
  client (unreviewed security code).
- **Modern pages.** Netscape 1998 layout has no modern CSS. Pages will look
  like 1998 renderings of them; heavy sites may be unusable. The test list
  defines what must work.
- **Memory.** Large pages and images may not fit; we need a budget and
  graceful failure ("not enough memory" rather than a crash).
- **The 1998 code.** Untried parts of the engine may need fixing as we
  switch them on.

## Open decisions

- **The memory budget.** The About box shows free heap now and the lowest
  since launch. First reading, on the IIci after the three local test
  pages: about 2.6 MB used (mostly the program itself) of the 8 MB
  partition's 7.7 MB heap. Real sites will need more; measure them once the
  site test list exists.
- **The site test list.** Deferred until milestone 2 (HTTPS) is done.

## How to work on it

- Our code is in `cmd/macfe68k`. Fix Netscape's code in place, keeping the
  change small.
- Confirm a bug in the emulator before fixing it (`claude/test.md`).
- Our code must have no warnings under `-Wall -Wextra`.
- Commit only when asked.
