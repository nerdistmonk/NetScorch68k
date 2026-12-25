# NetScorch: finished work

The notes on each finished plan item: what was wrong, how it was fixed and
how it was checked. They are here so the same problems aren't found
twice; `plan.md` keeps what is left. Items are in the order they were in
the plan, and open issues found along the way are listed in `plan.md`.

## Milestone 0: Foundation

- The whole engine builds for the 68020 and runs on System 7.
- HTTP over NSPR and Open Transport.
- Page window with scrolling; File and Go menus; Back.
- Text and styles, colours, rules, lists, tables and borders, all form
  controls, links, GIF and JPEG images with transparency.
- Netscape's alerts and confirm dialogs.
- Failed internal checks show an alert and carry on.

## Milestone 1: A browser you can use on plain HTTP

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
      `FO_CACHE_AND_PRESENT` (history list item), so they go through it.
      Checked with `claude/tools/ghist.py`: pages are in the file, with
      their titles.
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
    frame). Unlike Netscape, ALT text too wide for the box is cut off at
    its edge (whole characters) instead of being left out. Layout drew these only with a compositor (`lo_ImageDelayed`);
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
    an animated backdrop shows its first frame (a deliberate change from
    1998, which repainted the whole page offscreen on every frame: without
    a compositor each frame would redraw the visible page, flickering and
    tying up a IIci). CSS tile modes are honoured.
    Checked with `testpages/bg.html` (body; scrolling keeps the tiles
    aligned), `bgcell.html` (cell, GIF over BGCOLOR, table background,
    row overriding table) and `bgmiss.html` (404s: colours only, no
    icons); `m1.html` unchanged.
- Table backgrounds between cells: done. Netscape copied a table's
  `BGCOLOR` and `BACKGROUND` down to its cells, so `CELLSPACING` gaps
  showed the page (as in Netscape 4). CSS 2.1 (17.5.1) says the gaps show
  the table's background, and today's HTML maps `bgcolor` to it. Now,
  without a compositor, `lo_DisplayElement` (laydisp.c) paints the table's
  colour and image under the whole table before its cells; the image is
  loaded once per table (`bg_image` on `lo_TableRec`, by `lo_LoadBackdrop`
  in layimage.c) and tiles from the table's corner. Cells no longer take
  the table's image, nor its colour when it has an image (it would cover
  the image); a colour-only table's cells still take its colour, so text
  backgrounds stay right. Row colours and images still go to their cells.
  Checked with `testpages/cellspace.html` on the Quadra setting (first draw
  and after scrolling); `bg.html`, `bgcell.html`, `m1.html` and
  `index.html` otherwise unchanged.
- Table memory leaks and a crash on leaving a page with a captioned table:
  fixed. Found on the HTML 3.2 spec, which lost about 700 KB per visit
  and crashed NetScorch (or froze the Mac) after a few visits.
  - `cell_bg_image` (ours, for backdrops without a compositor) was set
    only for table cells, so a caption cell's held arena garbage that
    leaving the page "freed" (error 3). It is now cleared wherever a cell
    is made (laycell.c, layblock.c, laycols.c).
  - `lo_fill_cell_array` (laytable.c) still cut each row's cell chain, as
    1998 did when `lo_EndTable` freed cell records through the cell
    array; that free was moved to the table's recycling, which walks the
    row lists, so every cell record but the first in each row (with its
    re-parse tags) leaked. The cut is gone.
  - `lo_FreeCaptionCell` freed the caption cell, which the line list also
    frees, and first cleared its `next`. As it runs while the line list is
    being recycled, everything after the caption (the rest of the table
    and page: text, images) was never freed. It now only drops the cell's
    pointers into the table record. Both are 1998 bugs.
  Checked on the IIci setting: `tables.html` (the spec's two tables) six
  times and the spec page three times with no crash; free memory back on
  the start page now stays put (a few hundred bytes per visit, history).
  The spec page's low point is about 2.4 MB free of 7.7 MB.
- Memory partition: 12 MB minimum, 16 MB preferred (`size.r`), up from
  8 MB. The HTML 3.2 spec, the heaviest page so far, used about 5.3 MB of
  the 8 MB partition; the rest is room for real sites and large images.
  It needs a Mac with 20 MB of RAM (16 MB leaves 10.7 MB free).
  The "heap corruption" under `many.html` (requests overwritten, 400s,
  stalls) was memory starvation on the 8 MB partition; it went away at
  12 MB.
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
    `prefs68k.c` now evaluates each script in ~1 KB pieces (later 512),
    split at top-level line ends, and `fe68k_Yield()` (`fetimer68k.c`: an empty-mask
    `WaitNextEvent`, at most every 6 ticks) runs between pieces. The
    longest piece takes 0.9 s. Verified with the ping probe: the daemon
    stays connected through launch.
  - First page load: done. Measured with a temporary tick trace (gdb
    sampling slows the IIci about 3x, so its timings were misleading).
    Netlib passes a whole read to the parser, and the 1 KB start page was
    laid out in one 170-tick call (~40 tags of 3-19 ticks each).
    `process_tag` in `browser.c` wraps `LO_ProcessTag` and yields after
    each tag. The end of launch still had 41-54-tick pref pieces, then the
    user prefs and `JS_GC` (29 ticks) without a break, so `CHUNK` is now
    512 and `pref_InitInitialObjects` yields before returning (launch is
    ~0.5 s longer). 512 exposed a splitter bug: it split after a function
    header line whose `{` is on the next line, so the script failed and
    `PREF_Init` silently stopped after 3 pieces. Pieces now end only after
    a line whose last code character is `;` or `}`; checked offline by
    compiling every piece of all five scripts at 256/512/1024 bytes.
    Result on the IIci: the longest stretch without a yield after `main`
    is ~43 ticks (an image decode plus a draw), and pings fail only in the
    ~4-6 s before `main`, while the Segment Loader loads the 2.7 MB code,
    which the app can't share.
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
  - Get URL ('GURL' 'GURL', the URL as text), as Netscape's Mac versions
    had: loads the URL in the front window (opening one if none). Added
    18 Dec 2026 so tests send a URL in one bridge round trip
    (`ab.open_url`) instead of typing it: on the uncapped Quadra
    `big.html` took 1.5 s that way against 6.3 s with `goto`. A 322-
    character URL arrives whole; an event without a URL answers -1701.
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
    Netscape had blacked out (its "N" badge) erased. Neither 1998 app
    icon could be used: the lighthouse is excluded by NPL section III,
    and the ship's wheel was Navigator's emblem (the marks are now
    AOL's).
  - App icon: a new one, a wooden telephone pole on fire (ID 128, all six
    sizes and depths), drawn as text in `claude/tools/icons/appicon.py`,
    which prints the resources for `bundle.r`. In black and white the wood
    is outlined and the fire has a black edge. Seen in the Finder after
    deleting the disk's `Desktop DB`/`Desktop DF` (the Finder kept the
    old icon cached by creator code until they were rebuilt).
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
- Return in a form's text field: done, by WHATWG implicit submission
  (HTML 2.0 and Netscape 4 submitted only a form with one text field).
  `qdfe_key` used to drop Return and Enter in one-line fields; it now
  returns the submit data, as `qdfe_click` does. With a Submit button,
  Return acts as the first one (its name and value are sent), and does
  nothing if that button is disabled. With none, it submits only if the
  field is the form's only text or password field. Image inputs aren't in
  layout's form element list, so they are never the default button.
  Verified on the Quadra with `testpages/submit.html` (all four cases).
- Location field after a failed load: kept as in 1998. The 1998 Mac
  front end (`CURLEditField.cp`) puts the URL in the field when a load
  starts and again when a new page is laid out, and never puts the old one
  back, so a failed load leaves its URL there to correct. The first click
  selects the whole field, as here.
- Edit menu: Undo, Cut, Copy, Paste, Clear and Select All, for the
  Location field and the focused form field. Taken from the 1998 Navigator
  Edit menu (MENU 301 in `Menus.cnst.rsrc`), without its Copy Link
  Location, Find, Search and Preferences items. As `mforms.cp`, Cut, Copy
  and Clear need a selection, Select All needs text, and a password field
  can't be cut or copied; Paste replaces its selection.
  The clipboard is the Scrap Manager's, so text moves to and from other
  applications (tested with SimpleText). Pasting into a one-line field drops
  line breaks and stops at MAXLENGTH. A desk accessory gets the commands
  through SystemEdit. Undo is one level, as PowerPlant's LUndoer, with its
  wording ("Undo Typing", "Redo Paste", "Can't Undo"); typing in a run
  undoes as one step, and a click, an arrow key or a menu command ends the
  run. Unlike LUndoer, which kept the last action for the window, it is
  dropped when the focus moves to another field or the page changes. Copy
  leaves it alone.
- Cookies are saved at quit. The app now quits in the Mac front end's
  order (`CFrontApp::~CFrontApp` in `uapp.cp`): write out and close
  history, `NET_CleanupCacheDirectory`, then `NET_ShutdownNetLib`, which
  saves cookies and writes out and closes the cache index, then prefs.
  `xpHTTPCookie` had the same `":"` name problem as history; it is now
  "MagicCookie" in the app's folder, the 1998 name (STR# 300). Saving also
  wrote every expiry as 0: `NET_SaveCookies` printed the 8-byte `time_t`
  with `%lu`, which on the 68k reads the high word, so it is cast to
  `unsigned long` now. Checked on the Quadra with `cookie.html`: the file
  lists the cookie with its 2030 expiry, the next launch sends it with
  every request, history and the cache index are still written at quit,
  and quitting during a load exits cleanly.
- History after a crash: closed, no change. The open issue said a crash
  after history spilled out of its 64 KB buffer pool would leave a file
  with no valid header. It doesn't: `glhist.c` syncs the database every 30
  stores (`SYNC_RATE`, as in 1998), which writes the header. Checked on the
  Quadra: after loading 2,000 new image URLs (`many.html`), the file read while the app
  was still running (what a crash leaves) had a valid header and 1,108
  entries. Put back as the history file, it opened at the next launch,
  visited links showed as visited, and it saved cleanly at quit. A crash
  loses at most the last 29 visits; the header's key count then stays
  that much low, which only affects when the table grows.
- Open Transport socket mix-up under many connections. Every endpoint's
  notifier was given the same context, the PRThread, so an event on any
  endpoint woke whatever that thread was waiting on. `CreateSocket` could
  take another endpoint, and `OTBind`/`OTConnect` waits ended early with
  `kOTOutStateErr`, which tripped `PR_ASSERT(0)` at `macsockotpt.c:170`.
  Each provider now gets its own `NotifierContext` (endpoint plus
  waiting thread), and the notifier wakes the thread only if it is
  waiting on that endpoint (`md.waitRef`). Checked on the Quadra: four
  `many.html` runs (2,000 images each) with no assertion.
- A host name starting with "." (".0.2.2") no longer asserts.
  `inet_addr` returns -1 on a bad address instead of asserting, and the
  `PR_ASSERT(0)` in `mkconect.c` when `PR_StringToNetAddr` fails is gone,
  so the name goes to DNS. Checked on the Quadra: the alert says the
  server can't be found.
- Plain text. `text/plain` is registered for display with
  `NET_PlainTextConverter` (`txview.c`), as in `cvmime.c`: it sends the
  text to the HTML parser after a `<PLAINTEXT>` tag. `file:` URLs got no
  type at all, because nothing loaded the built-in extension table;
  `NET_InitFileFormatTypes(NULL, NULL)` now runs before prefs are read, as
  in `CFrontApp::ProperStartup`. Local `.html` files had only worked
  because the content was sniffed. Folder listings now show each file's
  type ("Plain Text", "Hypertext Markup Language"). Checked on the Quadra
  with `plain.txt` over HTTP and from the disk, a local `.html` file, and
  both kinds of folder listing.
- Open Documents with a `/` in a file name. `fsspec_url` turned each name
  into a URL path piece as is, so `a/b.html` became `/untitled/a/b.html`
  and wasn't found. As in `CFileMgr::EncodeMacPath`, a `/` in a name now
  becomes `:` (which can't occur in a Mac name), escaped to `%3A`, and
  `url_to_native` turns `:` back into `/` for `file:` paths.
  `XP_PlatformFileToURL` and `ConvertMacPathToUnixPath` swap the same way.
  Folder listings (`XP_ReadDir`) show such a name as `a:b.html`, so its
  link works; 1998 left those names alone and the file dropped out of the
  listing. Checked on the Quadra: launching with `a/b.html` opens it, the
  listing shows `a:b.html` and its link opens it, and `My Page.html`
  still works.
- Image inputs submit. `<INPUT TYPE=IMAGE>` is laid out as an image
  flagged `LO_ATTR_ISFORM`, and `qdfe_click` only handled form elements.
  A click on one now saves the focused field and calls
  `LO_SubmitImageForm` with the point inside the image, border not
  counted, as `CHTMLView.cp` did. Checked on the Quadra with
  `imgform.html`: a click 4 pixels into the image sent
  `q=hello&go.x=4&go.y=4`.
- Entities. Every `&amp;`, `&lt;`, `&copy;` and `&#233;` showed as `?`
  (or a wrong character): the parser turns them into Unicode and
  `INTL_UnicodeToStr` converts that to Mac Roman with the 'UFRM'
  resource, which the app didn't have. `unicode.r` now builds in the
  1998 'UFRM' and 'UTO ' tables (`ufrm.r`) for the single-byte Mac
  charsets: Roman (and its Icelandic variant), Central European,
  Cyrillic, Greek, Turkish, Symbol and Dingbats. The CJK tables, about
  2 MB, are left out. 1998's Cyrillic 'UTO ' included the Dingbats table
  by mistake; it uses the Cyrillic one now. The tables are copied
  unchanged (bar line endings) to `lib/libi18n/unicode/`. Checked on the
  Quadra with `entity.html`: named entities and decimal references show
  correctly, in `<CODE>` too.
- Reload leaks. Each reload lost 104 bytes on the start page, more on
  pages with lists, coloured table rows or forms (about 1.9K a reload
  was seen in the About box). Three causes, all from 1998:
  - `lo_BeginCellSubDoc` (`laytable.c`) copied a `<TR BGCOLOR>` colour
    into each cell, then copied it again and lost the first copy.
  - `lo_ScrapeElement` (`layfree.c`) never freed the tag saved with each
    `LO_LIST`; it now does, as for `LO_BLOCKQUOTE`.
  - Our reload built a fresh URL, so layout made new form, embed and
    grid lists and replaced the history entry's without freeing them.
    Reload now hands layout the entry's lists to reuse. As in Netscape,
    when the page comes from the cache (a 304) typed form text is kept.
  - Checked on the Quadra with a malloc tracker: 20 reloads of the start
    page left the block count and bytes unchanged; `form.html` kept
    "abc" across a reload.
- Boxed-element leak (24 Dec 2026). `lo_SetStyleSheetBoxProperties`
  (`laytags.c`) never freed the padding and border-width strings it made
  for a box's table. Reloading the Terminator 2 article, replayed, lost
  about 68K a time; now about 15K (`heapsnap.py`). The rest was border
  values in `laytags.c` and the padding values in `lo_BeginTable`
  (`laytable.c`). With those freed too, memory in use was the same after
  each reload: Terminator 2 (two readings), and a page of 150 floats and
  120 nested tables that had lost about 66K a time (five readings).
- Error dialogs say NetScorch, not Mozilla. `allxpstr.h` takes the
  product names from `xp_brand.h` when `FEATURE_CUSTOM_BRAND` is defined,
  a switch 1998 left for branded builds; `cmd/macfe68k/xp_brand.h` names
  NetScorch and CMake defines the switch. The User-Agent and JavaScript's
  `navigator` still say Mozilla and Netscape, for sites that check them.
- `https:` is refused until milestone 2, typed or redirected to: netlib
  sent it in the clear to port 443. Without a proxy, `mkgeturl.c` now
  fails the load with "NetScorch can't open secure (https:) pages yet"
  (`MK_NO_SECURE_HTTP`, a new message in `allxpstr.h`); through a proxy
  it is still fetched. Checked on the Quadra with `modsrv`'s `/redir`:
  the 301 to `https://` shows the message and nothing else reaches the
  server; a typed `https:` address does the same.
- F5 reloads the page (key-down only, so holding it doesn't repeat). The
  up and down arrow keys scroll the page 48 pixels (three lines) per
  press, and repeat, when neither the address field nor a text field on
  the page has the focus; otherwise they go to the field. Checked on the
  Quadra with `long.html`. Page Up, Page Down, Home, End, space and
  Shift-space scroll too (December 2026); space still ticks a box or
  presses a button that has the focus.
- Leaving `many.html` no longer trips `client_deleted`
  (`ilclient.c` line 1350); likely fixed by the socket fix. Checked on the
  Quadra (33 MHz limit): Back after the page said Done, with no assertion.
  The page takes over 20 minutes there and starves AppleBridge meanwhile.
- Several windows. File > New Window (Cmd-N) opens one on the home page,
  20 pixels below and right of the front window, made smaller if it
  would run off the screen. Each window has its own context, history,
  scroll position, address field and status bar: `browser.c` keeps them
  in a `bwin` per window and `qdfe.c` a `qdfe_view` per context, and
  engine callbacks find theirs from the context. Images draw into their
  own context's window.
- File > Close (Cmd-W) and the close box close a window, freeing its
  context in the order of macfe's `CNSContext::NoMoreUsers` (interrupt,
  discard the document, end the history session). Closing the last
  window leaves NetScorch running, as on the Mac; New Window and Open
  Location (which then opens a window) still work, and Close and the Go
  menu are dimmed. Checked on the Quadra: each window navigates, goes
  Back and keeps typed form text on its own; 10 windows opened and
  closed, 4 of them while still loading, left free memory at 13065 K
  against 13066 K before.
- Chunked pages, and gzip garbage, found when the user tried the
  milestone 1 prototype on real sites (Python's `http.server` answers
  HTTP/1.0-style and hid both; test with `modsrv`, which keeps
  connections open and sends chunked, gzip-if-asked pages):
  - Chunk sizes (`2bc`) showed in pages: the 1998 chunked decoder in
    `cvchunk.c` was compiled but never registered. It is now; it also
    spun forever when a CR and its LF arrived in separate reads, and
    leaked, both fixed.
  - frogfind showed binary: `Accept-Encoding` said `gzip`, which nothing
    could decode. It said `identity` until gzip and deflate pages were
    done (below).
  The other HTTP details today's servers expect were already there or
  done separately: the `Host` header, a `User-Agent` (Mozilla/5.0, see
  "Error dialogs say NetScorch") and redirects (303 and 308 below).
- A name that doesn't exist (NXDOMAIN, e.g. frogfind.net) stopped on
  "Assertion failure: 0, at nsprpub/pr/src/md/mac/macsockotpt.c:188"
  before the "unable to locate" dialog. Open Transport reports it as
  `kOTBadNameErr`, which `macsock_map_error` didn't list. It now maps it
  to `PR_DIRECTORY_LOOKUP_ERROR`, the other likely OT errors to their
  NSPR errors, and anything else to `PR_UNKNOWN_ERROR` without
  asserting. Tested with the DNS method in `plan.md` (Testing).
- 303 and 308 redirects. `mkhttp.c` knew only 301, 302 and 307 and
  showed a 303 or 308's own body. 303 now redirects with GET, dropping
  any POST body, like 301 and 302; 308 keeps the method and body, like
  307. Checked on the Quadra with `post.html` on `modsrv`, which POSTs
  through each code to `/echo`: 301, 302 and 303 arrive as GET with no
  body, 307 and 308 as POST with the body; a GET through 303 or 308
  also works.
- 1xx interim responses (RFC 9110 15.2). 100 Continue was only handled
  when it arrived on its own, and other 1xx not at all. Two bugs, seen
  with `modsrv`'s `/info100`, `/info102` and `/info103`:
  - A 102 or 103's header lines were not skipped, so the real
    response's status line showed as page text, and the load never
    ended.
  - When the 1xx and the real response came in one read, the real one
    was left in the line buffer while `net_parse_first_http_line` read
    the socket again for more, so the page never finished. (The old
    loop meant to skip blank lines after a 100 also tested the same
    byte each time.)
  Now every 1xx but 101 (we never ask to switch protocols) is dropped
  with its header block, up to the empty line, waiting for more data if
  the block is incomplete; anything after it is parsed before the
  socket is read again. Checked on the Quadra: 100, 102 and 103, in one
  write and 0.5 s apart, show the page and finish, on one kept-open
  connection.
- Message framing (RFC 9112 6.3). Both bugs shown first in the host
  harness with `modsrv`'s `&tecl` and `&cl2`:
  - A chunked page that also had a `Content-Length` stopped after that
    many bytes, and the rest spoiled the next response on the kept-open
    connection (the next load hung). A chunked body now ends only at its
    last chunk; the `Content-Length` is ignored.
  - With two `Content-Length`s that disagree (separate lines or a list
    such as `10, 20`), the last one won, so the load waited for bytes
    that never came and ate the next response. The page now fails with
    "The server sent conflicting lengths for this page, so it can't be
    read safely." (`MK_BAD_HTTP_LENGTH`, -474) and the connection is
    closed. Repeats of one value (`5, 5`) are fine.
  Already right, now in the harness: a 204 claiming a body, and a 304
  with the page's full `Content-Length`; the next request on the
  connection works after each. A HEAD response stops at its headers
  (`HTTP_SETUP_STREAM`); nothing in NetScorch sends HEAD yet. Checked
  on the Quadra: the chunked page loads whole, the alert shows, and the
  next page loads.
- Chunked trailers (fields after the last chunk). `cvchunk.c` parsed
  them as headers, so with `modsrv`'s `&trailer` a finished page's
  record turned to `text/plain` and length 5. They are now read and
  dropped (RFC 9110 6.5), including one split across reads; checked in
  the host harness.
- Resuming a stopped download. After a Stop on a server that takes
  ranges, the next load replays the cached part and asks for the rest.
  Three bugs, shown in the host harness (new `-s BYTES` Stop and
  `modsrv`'s `/ranged/X`):
  - The resumed page was corrupt: Stop writes "Transfer interrupted!"
    into the stream, so it went into the cached part too, and the range
    asked for started 37 bytes late. A page cut off that way is now kept
    only for history and loaded whole next time.
  - A 416 left the partial page and an "error 416" alert, and a 200 in
    reply to a range request gave "network error (I/O error)". Both now
    drop the cached part and load the whole file again
    (`net_http_restart_whole`).
  - `Content-Range: bytes */467` (sent with a 416) left the parsed
    values unset; both range parsers in `mkutils.c` now check the parse.
- Stop could miss a window's loads. `FE_GetContextID` in
  `cmd/stubfe/stubctxt.c` returned nothing (on the Mac whatever was in
  `d0`), so netlib compared garbage IDs when deciding which loads
  belonged to the window. Found because Stop did nothing in the ASan
  harness build. It now returns the context pointer, as the 1998 Mac and
  X front ends did.
- Host harness only: the Unix `xp_TempName` (`lib/xp/xp_file.c`) wrote
  past a global buffer (found by ASan); the Mac uses its own version.
- Downloads. Anything the browser can't show, or a `Content-Disposition`
  attachment, used to end with "unable to convert"; it is now saved to
  disk, following the 1998 Mac front end (`msv2dsk.cp`).
  - Netlib (`NET_StreamBuilder`, `mkstream.c`) sends such a page to
    `FO_SAVE_AS` and marks it `saving_to_disk`; the cache converter
    leaves it out of both caches. A file whose name says it is
    compressed (`.gz`, `.tgz`, `.z`, `.zip`) is saved as sent even with
    `Content-Encoding: gzip`.
  - `cmd/macfe68k/download.c`: the Save dialog (the name filled in, in
    MacRoman), then the file is created with its Finder type and the
    load moves to a context of its own (`NET_SetNewContext`), so the
    page window's Stop and new pages leave it alone. A progress window
    shows the bytes, the time left and a bar; Cancel, its close box,
    Cmd-. and Escape stop it and delete the part saved, as does
    quitting. Disk-full and other file errors show an alert (not yet
    tested).
  - `cmd/macfe68k/dlname.c` (also built into the host harness): the
    name, from `Content-Disposition` or the URL, cleaned of folder
    parts, colons and control characters and cut to 31 bytes keeping
    the extension; type and creator from the `mime.*` prefs, by MIME
    type then extension, with `TEXT` for text. Unknown types are
    `????`/`????`.
  - `Content-Disposition` (RFC 6266) parsing rewritten
    (`net_ParseContentDisposition`, `mkutils.c`). 1998 split the value at
    every `;`, so a quoted name holding one was cut, and it ignored
    `filename*` (RFC 8187), spaces around `=` and backslash escapes.
    `NET_RemoveQuotes` read, and could clear, the byte before an empty
    value (`filename=`).
  - Apple Events (Open Application, Open Documents, Get URL) now reply
    first and the main loop starts the load. Netlib can read a
    kept-open connection inside `NET_GetURL`, so the Save dialog opened
    inside the handler and the sender got no reply until it closed
    (seen as an AESEND timeout, -1712).
  Checked in the harness (15 download cases, also under ASan) and on the
  Quadra: names including "café – résumé.txt" from `filename*`, types,
  Cancel in the Save dialog, Replace, Cancel/close box/Cmd-. during a
  download, browsing and page Stop during one, and quitting.
- Host harness only: `PR_Poll` (`prshim.c`) passed Linux's `POLLERR` on
  without a read or write flag, so netlib couldn't find the ready socket
  and asserted ("couldn't find the active socket", about 1 run in 150 at
  the `/reset` case). It now reports only the flags asked for, with
  errors and hang-ups as readable and writable, as the Mac's `_MD_poll`
  does; 600 runs clean. `modsrv`'s gzip output no longer holds the time,
  so `expected.txt` sums stay put.
- Empty bodies and error statuses. Any response with `Content-Length: 0`
  (200, 404, 503, any status) on a kept-open connection waited for the
  30-second timeout and then said "Transfer interrupted!": netlib takes a
  length of 0 to mean "unknown" and waited for a close. It now ends at
  once (`mkhttp.c`). An error status (4xx/5xx) with no page, which left a
  blank window, now brings an alert: "The server is busy (error 503)."
  for 429 and 503, "The server reported error 404 and sent no page." for
  the rest, plus "Try again in 2 minutes." when `Retry-After` was sent
  (seconds or an HTTP-date, measured from the server's `Date`). Error
  pages with a body are shown and not cached, as before; an empty error
  body ended by a close gets the same alert instead of "Document
  contains no data". An empty chunked error body still shows blank.
  `modsrv` gained `/status/NNN` (`?retry=`, `&empty`, `&close`).
- Proxy login (407). Only Basic worked: a Digest-only proxy asked for a
  password and then never sent it, and with several challenges offered
  the header was cut at the first `;`, so Basic was always picked. Shown
  in the host harness with `modsrv` as the proxy. Proxies now share the
  401 code: every challenge is read, the best one used, Digest (all the
  forms below) answered, a `stale` nonce retried without asking. The old
  proxy header parser went with it; Fortezza proxy logins, which the
  stubbed security library always failed, now say the scheme isn't
  supported. The harness gained `-x HOST:PORT`; `modsrv` acts as a
  proxy for absolute URLs (407 under `/auth/KIND/`).
- HTTP login (401, RFC 9110 section 11; Digest RFC 7616). The Mac had no
  login dialog (netlib called a password-cache stub that always said
  cancel), so even Basic never asked; shown in the host harness with
  `modsrv`'s `/auth/basic/`. Now:
  - A modal dialog asks for name and password (shown as bullets) and
    keeps them for the session only (`browser.c`, `fe_login`).
  - Digest with MD5, SHA-256 and their `-sess` forms, `qop=auth` and the
    older RFC 2069 form without qop, `userhash`, and a `stale` nonce
    answered again without asking. MD5 and SHA-256 are new
    (`mkhash.c`), checked against Python's `hashlib`.
  - Several `WWW-Authenticate` headers, or several challenges in one,
    were cut at the first `;`/`,`; they are now all read and the best
    one used (SHA-256, then MD5, then Basic).
  - Fixed while there (1998 bugs, found with ASan): a retry after an
    empty name freed it twice, and the host name and an offered name
    leaked.
  The harness gained `-l USER:PASS`; `modsrv` gained `/auth/KIND/`.
  Checked on the Quadra: the dialog shows, a Digest login loads.
- Connection reuse (RFC 9112 section 9). Closes after a page, with or
  without `Connection: close`, already worked, as did retrying a GET
  once when a reused connection was reset. But a POST was retried too:
  shown in the host harness with `modsrv` (`-d a=1` to `/reset` on a
  reused connection; `/posts` then said 2), so a form could be
  submitted twice. Now a POST never takes a kept-open connection
  (`mkhttp.c`, where cached connections are looked up); a new
  connection isn't retried, so a reset shows the error and the POST
  went once. Costs one connect per form submit. The harness gained
  `-d` for POSTs; `modsrv` gained `&fin`, `&close` and `/posts`.
- Caching rules (RFC 9111). Shown in the host harness by loading a
  `modsrv` page, another page, then the first again as a link:
  - `no-store` pages were kept and served from the cache.
  - `max-age` was read only as the first `Cache-Control` directive
    (`public, max-age=0` did nothing) and only if `Date` came before
    it.
  - `Age` added the current time to `expires`; on the Mac's 32-bit
    `time_t` that overflowed, so any page with `Age` (as from most CDNs)
    counted as stale and was revalidated every time.
  - `Vary` was ignored, so `Vary: *` or `Vary: Cookie` pages were reused.
  Now `mkhttp.c` notes every `Cache-Control` directive, `Age` and `Vary`,
  and once the headers are in sets the expiry (`net_set_freshness`): the
  lifetime (`max-age`, else `Expires` less `Date`) less the age (`Age`,
  or how far `Date` lags the local clock), capped at a year. `no-store`
  is treated like `no-cache` (kept only to redraw the current page; a
  link fetches it again). A `Vary` on anything but the `Accept` headers
  and `User-Agent`, which netlib always sends the same, isn't kept
  either, since the cache holds one copy per URL. `private` and
  `s-maxage` are for shared caches and are ignored; stale pages are
  always revalidated, which covers `must-revalidate`. The harness now
  counts each load as a session history entry, as the memory cache
  needs. Checked on the Quadra: a `no-store` page is fetched again after
  another page; a `max-age=3600` page with `Age: 5` isn't.
- gzip and deflate pages (`Content-Encoding`). Pages came out as binary
  if a server compressed them anyway, and `Accept-Encoding` said
  `identity`. It now says `gzip, deflate`:
  - zlib 1.3.1 (unmodified, inflate side only) is in `modules/zlib`,
    built as its own library at -O2.
  - `network/cnvts/cvunzip.c` is a new decoder; only the 1998 file's
    stream plumbing was kept. It handles gzip and x-gzip, deflate and
    x-deflate (zlib-wrapped or raw, judged from the first two bytes),
    gzip members joined end to end, and junk after the last member.
  - Damaged data shows "Corruption was detected in the compressed GZip
    file that was requested" (`mkmessag.c` now uses that string, where
    1998 showed "Communications exception (-336)"). This holds with
    `Content-Length` too: `net_pull_http_data` (`mkhttp.c`) used to set
    `MK_DATA_LOADED` over an error from the last block, where zlib's
    CRC check finds most damage, so the page ended as Done with no
    alert; it now keeps the error. Checked with `check.sh` and on the
    Quadra (one request, connection closed, next pages load). Data cut
    short shows what arrived and ends like a cut-off plain page.
  - `NET_RegisterContentDecoder` (`mkstream.c`) registers the decoder
    for every output except the cache-only ones, so the cache stores
    the encoded bytes (their size matches `Content-Length`) and decodes
    them again when read back. `NET_CacheConverter` keeps the original
    `content_encoding` for the cache entry, since the decoder clears it
    before the entry was written.
  Checked on the Quadra with `modsrv`'s `?enc=`: each coding, chunked
  and with `Content-Length`, renders; a 100 KB page reaches its last
  line as gzip, two members and raw deflate; Back, Forward and Reload of
  gzip pages work from the cache; six loads left free memory at
  12892 K against 12209 K before.
  Timed on the IIci setting (capped, 64 MB), `big.html` (68882 bytes,
  13369 gzipped) with `Content-Length`, from `goto` to "Document: Done",
  three runs each: plain 284.2, 289.5, 289.8 s (mean 287.8); gzip
  289.3, 286.7, 290.9 s (mean 289.0). Inflating costs about 1 s; layout
  takes nearly all the time.
- Front-end stubs that returned garbage. About 60 non-void stubs in
  `cmd/stubfe` (stubbm, stubctxt, stubedit, stubform, stubgrid,
  stubhelp, stublay, stubloc, stubmail, stubps, stubrdf, stubrgn,
  stubsec) had no `return`; in the Mac binary they were
  `link/nop/unlk/rts`, leaving whatever was in d0. Each now returns its
  "nothing done" value (NULL, FALSE, 0, -1 for `FE_GetURL`);
  `FE_StrColl` calls `strcoll`. Two were live:
  - `INTL_ResourceCharSet` gave `StrAllocCopy` a wild pointer, so
    `about:security` crashed (seen under ASan in nethost). It returns
    NULL, and the URL now fails cleanly.
  - `INTL_DefaultDocCharSetID`, called for every page and image without
    a charset, returned a different garbage csid each time (seen under
    gdb on the Quadra). As the 1998 Mac front end it now returns the
    `intl.character_set` pref (Latin-1), with `CS_AUTO` where libi18n
    allows. Raw Latin-1 bytes still show as Mac Roman: our
    `FE_GetSingleByteTable` (`fe68k.c`) returns NULL, as the 1998 'xlat'
    tables aren't built in (milestone 3). `entity.html` renders as before.
  `stubfe_extra.h` declared `STUBFE_DisplayAddRowOrColBorder` without a
  prototype and `stubfe_extra.c` took an `int` where the table's slot
  passes an `XP_Bool`; both now match the slot. Found with
  `warnscan.py`, which, with `fnhits.py`, came out of this work.
  `stubctxt.c`'s `HandleClippingView`/`DrawJavaApp` stubs are now under
  `TRANSPARENT_APPLET`, like their slots in `mk_cx_fn.h`, so `-Wall`
  no longer reports them as unused.
- HTML 4.01 elements and attributes (part of the full HTML 4.01 item in
  plan.md), checked in the guest with `html401.html` and the test pages
  `html4table.html`, `html4forms.html`, `html4fieldset.html` and
  `html4rules.html`:
  - The tag hash is generated again: the 1998 `gentab.pl` and
    `pa_hash.template` are restored (own commit) and fixed; key position
    4 is needed since "colgroup" and "colormap" collide without it.
  - `INS`, `DEL`, `DFN`, `Q` (nested quotes), `BDO` (reverses each text
    run, not across tags), strike drawing; hex character references and
    `&Omega;`.
  - `THEAD`, `TBODY`, `TFOOT` (a TFOOT given first is drawn last);
    `COL`/`COLGROUP` widths (relative `*` widths are left to normal
    sizing).
  - Table `FRAME` (sides of the outer border) and `RULES` (none, rows,
    cols, all; groups draws lines between row groups and COLGROUPs).
    Cells carry a hidden-sides mask (`border_hidden`) set in
    `lo_EndTable`. FRAME or RULES without BORDER get a 1-pixel border;
    RULES alone has no outer frame, as the spec says.
  - `OPTGROUP` (indented, label greyed) and `OPTION LABEL`/`DISABLED`;
    `BUTTON` (content as label, VALUE submitted, DISABLED greyed; an
    unclosed BUTTON ends at `</FORM>`).
  - `FIELDSET` is a groove-bordered box built from the same calls as
    CSS boxes, so it survives relayout; `LEGEND` is a bold first line
    inside it, not set into the border. `</FIELDSET>` closes tables left
    open inside it.
  - The OBJECT converters are registered (`macfe68k`), so OBJECT no
    longer brings up an alert.
  - Found along the way: a form field in a `WIDTH=100%` table hit the
    NULL-layer assertion in `cl_layer.c` on relayout;
    `lo_rl_FitFormEle` now moves the layer only when there is one.
  - Form controls stay inline in a paragraph, as HTML 4.01 and current
    browsers have it. The 1998 code ended an open `<P>` before every
    INPUT, SELECT, OPTION, TEXTAREA and KEYGEN, so `<P>Name: <INPUT>`
    put the field on its own line after a blank one. An unclosed BUTTON
    is now ended at `</FORM>` before the paragraph closes, so it stays
    on its line too.
  - Cell and caption alignment survives a table relayout. When a table
    was widened (WIDTH, or a percentage), each cell was reflowed at its
    new width, but the reflow moved the last line straight into the line
    array without aligning it. ALIGN=CENTER/RIGHT cells, TH (centred by
    default) and captions then sat at the left. The reflow now ends the
    last line with a soft break like normal layout (`layrelay.c`,
    `lo_rl_FlushLastLine`). Found in `html32.html`, section 3.
  - `LABEL`: clicking a label's text or image acts on its control as a
    click on the control would (checkbox and radio toggle, a text field
    takes the focus with the caret at the end, submit and reset buttons
    act; disabled controls ignore it). The control is the one whose ID
    the label's FOR names, before or after the label, or else the first
    control inside it. A label ends at `</LABEL>`, the next `<LABEL>` or
    `</FORM>`. Text and images inside it carry the label's number,
    copied the same way as their link, so it survives table reflow
    (which renumbers elements). A link inside a label is followed
    instead, and a click must be inside the text's own box (the hit
    test returns the nearest element on the line). Test page:
    `testpages/html4label.html`.
  - Gaps found by an audit against the spec's element and attribute
    indexes (`testpages/html4audit.html`, `html4audit2.html`):
    - Client-side image maps work: a click on a USEMAP image follows
      the first matching AREA (an AREA with NOHREF gives no link), and
      `<A SHAPE COORDS>` inside MAP defines areas too. A link around an
      ISMAP image gets `?x,y` (image coordinates, border excluded).
    - `INPUT TYPE=FILE`: Browse… (or the field) opens the Open dialog;
      the field shows the file name. A multipart/form-data form sends
      the file's contents with its name; other encodings send only the
      name. Netscape's ENCODING=MACBINARY is ignored.
    - An image OBJECT (TYPE `image/*`, or DATA that fetches as an
      image) is drawn as an image and its fallback content is skipped.
    - Cells inherit ALIGN from their COL/COLGROUP, then row, then
      THEAD/TBODY/TFOOT; VALIGN from row, then row group, then column
      (HTML 4.01 11.3.2.1). The cell's own attribute wins.
    - DIR on P, DIV and H1–H6 without ALIGN: rtl right-aligns, ltr
      left-aligns; children inherit it. Text isn't reordered (no bidi).
    - `<LI TYPE>` styles that item only, not the ones after it.
    - TITLE: the status bar shows the TITLE of the text, image or form
      control under the pointer, inherited from enclosing elements
      (`TITLE=""` cancels an ancestor's). An image map's AREA shows its
      own TITLE, otherwise the image's. Optional end tags (P, LI, DT/DD,
      TD/TR, OPTION) end a title's scope as the parser ends the element.
      Test page: `html4title.html`.
    - TABINDEX and keyboard focus: Tab and Shift-Tab move through
      links (one stop per A, however it wraps), linked AREAs, image
      inputs and enabled form controls. Positive TABINDEX comes first,
      lowest first, then 0 or none in document order; negative is
      skipped. A radio group is one stop (its checked button, else the
      first). Text fields take the caret with their text selected;
      anything else gets a dotted ring. Past either end the focus goes
      to the Location field, then round again. A click moves the
      starting point. Keys on the ring: Return follows a link; Space or
      Return presses a button or image input; Space toggles a checkbox;
      arrows check the next or previous radio in the group; Up/Down
      move a select's selection, and Space/Return open a popup; Return
      on a checkbox or radio submits the form implicitly. Tab in a
      TEXTAREA moves the focus instead of typing a tab. The page scrolls
      to show the focused stop. Test page: `html4tabindex.html`.
    - Disabled controls aren't submitted (HTML 4.01 17.13.2): the
      checks in `lo_get_form_element_data` were behind the never-defined
      `DISABLED_READONLY_SUPPORT`. Hidden inputs now keep `disabled`, a
      selected but disabled OPTION isn't sent, and SELECT DISABLED is
      parsed (drawn greyed, not a tab stop). Test page:
      `html4disabled.html`.
    - Controls outside a FORM (17.3) are drawn and work: the first one
      opens an implicit form that later ones join until a FORM starts
      (a stray `</FORM>` leaves it open). It is never submitted or
      reset, Return in its text fields does nothing, and it isn't in
      Page Info. Values survive table relayout and Back. Radios with
      the same name group only within one implicit form, so a FORM
      between two splits them. Test page: `html4formless.html`.
- Preferences (Edit > Preferences…, `prefsdlg.c`, `prefsdlg.r`): a
  movable modal dialog, a popup choosing among seven panels, saved to
  the prefs file on OK and discarded on Cancel.
  - Navigator: start with a blank page or the home page, and the home
    page URL, with Use Current Page (no longer hardcoded). Appearance:
    proportional and fixed fonts and sizes, text, background and link
    colours (Color Picker), link underlining, "Always use my colours".
    Images: load automatically. Cookies: accept all, only from the
    page's own server, or none, and "Ask me" (the prompt runs from an
    event queue in `browser.c`, so it can come up mid-load). Cache:
    memory and disk sizes with Clear buttons, and when to check a
    cached page (once per session, every time, never). Proxies: direct
    or a manual HTTP proxy and port, with a no-proxy list.
  - Helpers (`helpersdlg.c`): the `mime.*` table in a two-column List
    Manager list (type, and "Shown by NetScorch", "Open with app" or
    "Save to disk"), with New, Edit (or double-click) and Delete. The
    edit dialog takes the type, extensions, file type and the action;
    Choose… picks the application. Deleted defaults are blanked in the
    user's prefs; deleted user entries are removed.
  - Downloads honour "Open with": once saved, the file goes to the
    application by an Open Documents event if it's running, or by
    launching it (found through the Desktop Database on any volume).
    If it can't be found, an alert says the file was saved anyway.
  - Long alert text grows the alert to fit (`fit_alert`). Rez asserts
    on an empty `dctb` array, so the dialog colour tables are raw.
  - Test pages: `cookieask.html`, `prefsappear.html`, `prefsimg.html`,
    `helper.nst`.
- A View menu: Reload (Command-R), Stop Loading (Command-.) and Load
  Images. With "Load images automatically" off, Load Images lays the page
  out again from the cache, this time fetching its images. It is per
  window (a `loadImages` flag on the context, which also covers frames,
  checked in `lo_GetImage`), unlike Netscape's global
  `LO_SetForceLoadImage`, which another window finishing could cancel. It
  lasts until the window goes to a different page, so reloading or
  resizing keeps the images. Test pages: `loadimages.html`,
  `loadimages2.html`.
- Home: Go > Home (Command-H; System 7 menus can't show a Shift
  shortcut) and a Home button right of Stop, with a 16x16 house drawn
  after Communicator's (`toolbar.py`). It goes to the home page even when
  new windows open blank, and both are greyed when no home page is set.
- Running in the background (`size.r`: `canBackground`,
  `acceptSuspendResumeEvents`). Before, NetScorch got no time behind
  another application, so loads, downloads and Apple Events from other
  apps all stalled (a Get URL timed out, -1712). A dialog the user didn't
  ask for (an alert, a login, a download's Save dialog) waits in
  `fe_wait_front` while NetScorch is behind: its icon (`SICN` 128) flashes
  in the menu bar and the alert sound plays, and the dialog comes up once
  NetScorch is brought forward; a Quit meanwhile skips it. The cursor is
  left alone in the background. Open Documents was checked both ways
  (dropped at launch and while running).
- Images on their own. A GIF, JPEG or XBM loaded directly (a link to an
  image, an image URL, a local file) was offered as a download, because
  no presentation converter was registered for images and `mkstream.c`
  turns those into Save As. `IL_ViewStream` is now registered for
  `FO_PRESENT` on them (`browser.c`), so they show in the window, titled
  e.g. "GIF image 64x64 pixels", as in Netscape.
- GIF and JPEG files can be dropped on NetScorch (`bundle.r`: FREFs for
  `GIFf` and `JPEG`, sharing the document icon), as Netscape's
  ChooseDocument allowed. Checked in the Finder both ways: a GIF dropped
  on the closed app and a JPEG on the running one. `mkfile.c` sniffs the
  content, so the file needn't have an extension. `PNGf` waits for PNG
  decoding.
- "Always use my colours" now covers tables too. Table, row and cell
  BGCOLOR and BACKGROUND still showed, because without a compositor
  `laydisp.c` draws them itself and never checked the override. Now
  `lo_display_backdrop` skips them and `lo_LoadBackdrop` doesn't fetch
  the images (`LO_USER_OVERRIDE` in `layout.h`; dialogs keep their
  colours, as for the page). Changing the pref lays the page out again,
  so turning it off brings them back. Test page: `prefstable.html`.
- `pref_addChild` (`prefapi.c`, behind `PREF_CreateChildList`, which the
  Helpers panel and `dlname.c` use for `mime.*`) rewritten. Confirmed
  under ASan on the 1998 code, copied into a small test: a pref name over
  512 characters overflowed the stack (`buf` left without its NUL), and
  a child that is a prefix of one already listed was added twice
  (`mime.abc;mime.ab;mime.ab;`), because `strstr` found the longer name
  first. Now children are matched as whole entries, names may be any
  length, and the list doubles as it grows (freed if it can't). The
  Helpers list was checked in the emulator afterwards.
- Implicit function declarations in the 1998 code: all 88 gone (seen only
  with `-w` removed). Header fixes: `compat/unix.h` now includes
  `unistd.h` (for `dbm`), `plstr.h` in the crawler files, `xp_qsort.h` in
  `laysel.c`, `string.h`/`TextUtils.h` in NSPR's Mac files, prototypes
  for the Mac `_MD_*` functions in `_macos.h` (with an empty `_MD_YIELD`,
  as there are no native threads) and `compat/nsprtoolbox.h` for
  `nsprtoolbox.c`. The prototypes showed two bugs: `_MD_CloseDir`
  returned nothing, so `PR_CloseDir` read D0 left by `PR_Free` (seen in
  the generated code; nothing calls it yet), and `crawler.c` called
  `PL_strcat` with three arguments for `PL_strncat` (unreached code).
  Path parameters are `const`, as NSPR declares them. Pages, images and
  revisits checked in the emulator.
- Netscape's 1998 site crawler (`network/main/crawler.c`, `pagescan.c`,
  `robotxt.c`, `htmparse.c`) is left out of the app and the host harness
  (`list(FILTER ...)` in both `CMakeLists.txt`): nothing calls it. The
  sources stay as reference.
- `-Wint-conversion` in the 1998 code: all 9 gone. Eight were `NULL`
  used as a number or character (`et_moz.c`, `macio.c`, `mdmac.c`,
  `macsockotpt.c`); the object code is unchanged. The ninth was ours:
  `lo_align_attr` (`laytable.c`) took the attribute name as an `int`,
  which only worked because pointers are 32 bits on the 68k. Table
  pages checked in the emulator.
- The small warning classes in the 1998 code are gone (3,562 to 3,468):
  format, parentheses, dangling else, empty bodies, implicit int,
  pointer-sign, calloc argument order, unused labels, always-true or
  always-false tests, address tests in macros, shift counts, enum
  mismatches and the like. The object code was diffed before and after;
  only these changed:
  - `mkformat.c`: `for (...; !failed, i < n; ...)` ignored `failed`, so
    it went on writing after a failed write. Now `&&`.
  - `mime.c` `MISC_ValidateReturnAddress` wrote into the caller's
    `const` string and leaked a buffer (no callers).
  - `PREF_GetDefaultRectPref` scanned `%d` into `int16`s, writing 4
    bytes into each 2-byte value (no callers).
  - Bookmark, history and hotlist files printed 64-bit `time_t` dates
    with `%ld`, which on the 68k prints the high half (no callers yet;
    they now cast to `long`). `DIR_SaveServerPreferences` printed a
    buffer's address as `end_of_directories`; now the directory count.
  - `XP_Block` is `unsigned char *` on the Mac, as on Unix (it was
    `float *`, so `pa_parse.c` cleared a 4-byte float where it meant a
    string terminator).
  - PICS close callbacks returned `NowIn_ERROR` (6) as a `StateRet_t`;
    they now return `StateRet_ERROR`, which the caller checks for. The
    result maps to `NowIn_ENGINE` either way, so behaviour is the same.
  - The rest are register and stack layout, assert line numbers and the
    narrower `printf` arguments. Host harness and emulator pages pass.
- char-subscripts, misleading-indentation and sign-compare in the 1998
  code are gone (3,468 to 3,214). Object code diffed before and after:
  - `xp_str.c` `XP_TO_UPPER`/`XP_TO_LOWER` indexed their 256-entry
    tables with a signed `char`, so any byte above 0x7f read before the
    table (host ASan: `strcasecomp("café", "CAFÉ")` overflowed). They
    now index with the unsigned value.
  - Raw `isspace`, `isdigit` and similar calls take `(unsigned char)`.
    newlib tolerates negative indices, so only sign- versus
    zero-extension changed.
  - `lm_event.c` `event_setProperty`: an `else if` without braces made
    every unhandled slot (and `event.type`) store an uninitialised value
    into `event->modifiers` (seen in the 68k disassembly; JavaScript
    isn't on yet, see `jsevent.html`). Braces added.
  - The 1998 files mix tab widths: layout, network and Mac code use 4,
    JavaScript, mocha, PICS and NSPR use 8. No other indentation warning
    was a real control-flow bug; flagged lines had their leading tabs
    expanded (whitespace only).
  - sign-compare: each implicit conversion is now an explicit cast with
    the same meaning, and the object code is unchanged except in
    `xp_qsort.c`, which now follows FreeBSD (`pn - pd - (long)es`, a
    signed minimum). Three unsigned comparisons looked wrong but are
    not bugs:
    - `laytext.c` `lo_LayoutTextBlock`: x past the right margin does
      happen (gdb: a space after an over-wide image), and the unsigned
      test then leaves the line alone. A signed test was tried in the
      emulator: it added a blank line before a `NOBR` run and changed
      nothing else, so the unsigned test stays, with a comment.
      `overflow.html` covers it.
    - `laydisp.c`: its only caller, `lo_ClipImage`, never passes an x
      left of the image, which is never negative.
    - `prefapi.c` `PREF_GetCharPref`: a zero `*length` is handled
      before the copy; only a negative one (a caller bug) would
      overflow.
  - Host harness and emulator pages pass.
- unused-but-set-variable in the 1998 code (149 warnings, now 0). Most
  were dead stores and are removed; calls with side effects are kept
  and only their unused result is dropped. Code used only under
  `XP_UNIX`, `ALLOW_IMPORT` or `DOM` now declares its variables under
  the same condition. The Mac NSPR `_MD_LOCK`/`_MD_UNLOCK` evaluate
  their argument as `(void)`, so `cvar` in `prucv.c` counts as used.
  Removed calls, all checked in the 68k disassembly:
  - `picsapi.c` `target_callback`: `CSLabel_getRatingStr` leaked its
    string (160 bytes per rating, host LSan) and dereferenced
    `CSLabel_getLabelRating()` without a NULL check. Removed.
  - `layinfo.c` `LO_DocumentInfo`: two leaked `XP_STRDUP`s (no callers
    yet).
  - Pure getters, `strlen`, `XP_ListCount`, `strcasecmp` and `strncmp`
    whose results were unused (`mkgeturl.c` mailto flags that nothing
    read, `prefapi.c` lock-file hash compare: it still returns TRUE
    because MD5 is stubbed).
  - NSPR `_PR_INTSOFF(is)` with `is` unused is now `_PR_SET_INTSOFF(1)`.
  - Host harness and emulator pages pass.
- cast-function-type in the 1998 code (111 warnings, now 0). No call
  read a result its callee didn't return, so nothing changes at run
  time; the types now match instead of relying on the 68k ABI.
  - Event handlers in `et_moz.c`/`et_mocha.c` (71): now return
    `void *` as `PLHandleEventProc` expects; void ones return NULL,
    value ones return `(void *)(long)value` (callers already cast it
    back).
  - NSPR method tables in `prfile.c`/`prsocket.c` (31): the four
    generic `_PR_Invalid*` stubs called with extra arguments are
    replaced by one correctly typed stub per slot (`priometh.c`).
  - `stystack` vtable `Delete`/`Purge` now return void like
    `SML_Delete`/`SML_Purge`; `RULECALLBACK` returns void (its result
    was never read) and `libstyle.c` passes a typed wrapper.
  - `lm_nav.c` passes a `void (*)(void *)` wrapper for
    `PREF_SavePrefFile`.
  - JS `JSCLASS_NEW_RESOLVE`/`NEW_ENUMERATE` hooks are stored as the
    old type and cast back before the call (a defined round trip);
    the cast now goes through `void (*)(void)`.
  - Host harness and emulator pages pass.
- unused-variable in the 1998 code (55 warnings, now 0). Most are
  removed; those used only under `IDCT_SCALING_SUPPORTED`, `OJI`,
  `DOM`, `XP_WIN`, `ALLOW_IMPORT`, `HAVE_SOCKET_REUSEADDR` or
  `HAVE_SOCKET_KEEPALIVE` are now declared under the same condition.
  - `jsautocf.c`: the `PREF_EvaluateJSBuffer` call is kept, without
    its unused result.
  - `bkmks.c` `bm_SortSilent_1`: `(void)GETFRAME(context)` keeps its
    DEBUG assertion.
  - `mkaccess.c`: the outer `date` was shadowed by an inner one.
  - NSPR `_PR_IS_NATIVE_THREAD(t)` now evaluates `t` as `(void)`.
    That exposed `_PR_CreateThread` passing an undeclared `me`, which
    the old macro had dropped. `me` is now declared as the creating
    thread, as in later NSPR.
  - Where a removed local was a parameter's only use (5 stream
    callbacks), the parameter is marked `(void)`.
  - Host harness and emulator pages pass.
- unused-function in the 1998 code (31 warnings, now 0). All were
  static prototypes with no definition in this build.
  - `mime2fun.c` and `xp_tracker.c`: the prototypes are now under the
    same condition as their definitions (`MOZ_MAIL_COMPOSE ||
    MOZ_MAIL_NEWS`, `BUILD_TRACKER`).
  - Never defined anywhere, so removed: `FindBlock` (`xp_tracker.c`);
    `lo_ParseSinglePreformattedText` and
    `lo_ParseDoublePreformattedText` (`laytext.c`);
    `NET_InitAboutProtocol` and `NET_InitSecurityProtocol`
    (`mkgeturl.c`); `TagReferencedBlocks` (`TypesAndSwitches.h`).
  - The 68k code is unchanged apart from `__LINE__` constants;
    host harness passes.
- comment in the 1998 code (14 warnings, now 0). Each was a `/*`
  inside another comment; only comment text changed.
  - `layrelay.c`: two commented-out clean-up blocks (which held their
    own comments) are now `#if 0` blocks.
  - `laytable.c`: closed the comment on an `#if 0` line, and dropped a
    stray `/*` inside a commented-out block.
  - `et_mocha.c`: closed the mouse-move comment before the next one.
  - `htstring.c`, `htutils.h`: inner `/*` in commented-out code is now
    `//`.
  - The 68k code is unchanged apart from `__LINE__` constants;
    host harness passes.
- unknown-pragmas in the 1998 code (92 warnings, now 0; this also
  cleared 90 unused-parameter warnings). These are Metrowerks pragmas
  that GCC ignores.
  - 61 `#pragma unused (a, b)` are now `(void)a; (void)b;`, placed
    after the declarations. Where an `#if XP_MAC` guard held only the
    pragma, the guard is gone too. Dropped three casts whose
    parameter is used anyway (`timeout` in `_MD_PauseCPU`, `queue`
    in `_pl_destroyEvent` and `PL_DequeueEvent`).
  - 27 `#pragma mark` editor section markers are now comments.
  - `dither.c`: removed `#pragma peephole on`/`reset` (a Metrowerks
    optimiser switch with no GCC equivalent).
  - `npapi.h`: `#pragma options align=mac68k`/`reset` is now
    `#pragma pack(push, 2)`/`pack(pop)`. On m68k nothing is aligned
    above 2 bytes anyway, so struct layout is unchanged.
  - The 68k code is unchanged apart from `__LINE__` constants;
    host harness passes.
- unused-parameter in the 1998 code (1,831 warnings in 992 functions,
  now 0). Each function gained `(void)param;` casts, after the
  declarations (checked with `-Wdeclaration-after-statement`). Mostly
  callbacks and stubs whose signature is fixed by a function-pointer
  type. Dropping parameters from static functions was considered but
  not done: many are reached through token-pasted names (e.g.
  `STUBFE_##func`) or function tables, so it isn't reliably safe.
  - The 68k code is unchanged apart from `__LINE__` constants;
    host harness passes.
- Untagged warnings in the 1998 code (12, now 0). GCC prints these
  without a `[-W...]` tag, so earlier counts missed them.
  - `dbm/include/cdefs.h`: the GCC 2.5 version test (`__GNUC_MINOR__
    < 5`) also matched GCC 16.1, so `__attribute__` was defined away
    in `ndbm.c`. The test now checks `__GNUC__ == 2`. `__CONCAT`,
    `__dead` and `__pure` are only defined if the system hasn't.
    `ndbm.c` compiles the same.
  - `dbm/include/mcom_db.h`: the Mac endian, `O_ACCMODE` and `EFTYPE`
    defines are under `#ifndef`, as in `include/mcom_db.h`.
  - `include/libevent.h`: removed the unused `SIZE_MAX`/`SIZE_MIN`
    flags, which overrode `<stdint.h>`.
  - `_macos.h`: forward-declare `struct PRSegment` before the segment
    prototypes; `#undef MAXPATHLEN` before defining it (keeps 512).
  - `macsockotpt.c`: compare the `InetHost` address with 0, not NULL.
  - `jslock.c`: the SPARC asm used old multi-line string literals;
    now joined string literals.
  - No object file changed; host harness passes.
- missing-field-initializers in the 1998 code (931 warnings, now 0).
  Static tables now spell out every field:
  - JSFunctionSpec, JSPropertySpec, JSConstDoubleSpec, JSObjectOps,
    jsscan `struct keyword`, libi18n `csname2id_t` and the three
    `XP_AllocStructInfo` initializers get explicit zeros.
  - JSClass: new `JSCLASS_NO_OPTIONAL_MEMBERS` in `jsapi.h` (as in later
    SpiderMonkey) for classes that set no optional hooks; explicit zeros
    for the rest.
  - `lib/libparse/gentab.pl` passes gperf `-F ", 0"`, and `pa_hash.c` is
    regenerated so its empty slots are `{"", 0}`.
  - Data sections are byte-identical; code differs only in `__LINE__`
    constants. Host harness passes.
- Warnings a full compile finds but `-fsyntax-only` doesn't: the likely
  bugs (22 of 90). `/tmp/warn/run.py`-style scans must compile (`-c -o
  /dev/null`), not `-fsyntax-only`.
  - `stystruc.c` `SS_setString`/`SS_setNumber`: on a failed allocation
    freed the pair, then read its fields. Confirmed with ASan (forced
    `strdup` failure); now frees the fields first.
  - `layscrip.c` `lo_ProcessStyleAttribute`: freed `new_id` twice when
    `XP_NEW_ZAP` failed. Confirmed with ASan; that path now frees
    `scope_to` and `script_buff` instead (no leaks under ASan).
  - `macio.c` `SetLogFileTypeCreator`: `PStrFromCStr` wrote up to 256
    bytes into a `Str31`. Confirmed with ASan; now a `Str255`.
  - `jsarray.c`, `jsobj.c`: the failed-`realloc` paths were correct but
    written so GCC couldn't tell; now realloc into a temporary.
  - `jsnum.c` `js_strtod`/`js_strtol`: did `estr - cstr` after freeing
    `cstr`; the offset is now taken first.
  - `bkmks.c`: `bm_write_address` fell off the end (now `return 0`);
    `BM_ExpandHeaderString` (uncalled) freed uninitialised `name` and
    `address` without MOZ_MAIL_NEWS (now NULL).
  - `csstrlen.c`: `strncpy` of `"..."` without its NUL is now `memcpy`.
  - Host harness passes; only these files' objects changed.
- NSPR's libc replacements removed (`mdmac.c`): `strdup`, `strlen`,
  `strcmp`, `strcasecmp`, `exit` and `abort` now come from newlib. The
  old `strcmp` compared signed chars and `exit` skipped `atexit`
  handlers. The old `strlen` returned 0 for NULL; a temporary
  `--wrap=strlen` build that reported NULL callers found none at
  startup or over 35 test pages (all but `cookie` and `cookieask`).
  `memcpy` (BlockMoveData) stays for now. Host harness passes.
- Crash after leaving `html4disabled.html` on a first load (basilisk68k
  segfaulted on the next page). `html4audit.html` and `html4audit2.html`
  have `<object>`s; leaving a page before such a data fetch finished freed the
  `lo_ObjectStack` the fetch's `fe_data` pointed at, then
  `lo_ObjectURLExit` read `stack->object` (now the allocator's free-list
  link) and stored `LO_UNKNOWN` through it, corrupting the 48-byte free
  list; a later `XP_NEW(lo_TableRow)` got `0xffffabfc`. Warm-cache loads
  finished the fetch first, so didn't crash. Found with a temporary
  `malloc68k.c` build that walked the free lists on every call and logged
  to a file. The stack entry now records its `URL_Struct`, and
  `lo_DeleteObjectStack` clears its `fe_data`. All 11 `html4*` pages now
  load in one first-load batch; host harness passes.
- The last 67 warnings in the 1998 code (a full compile, not
  `-fsyntax-only`), then `-w` replaced by `-Wall -Wextra` in `OLDC`; a
  clean Mac build is warning-free.
  - Implicit fallthrough: intended ones annotated (`jcmaster.c`,
    `prdtoa.c`, `xp_reg.c`, `glhist.c`), `jsfun.c`'s `else case`
    untangled, and missing `break`s added (all harmless before):
    `libstyle.c` 'Z', `mkgeturl.c` 'H', `mkutils.c` 'A'/'T'/'s',
    `mkaccess.c` `JSCF_accept`, `macsockotpt.c` `T_UDERR`.
  - Unused functions and variables with no callers removed (e.g.
    `CheckFinalReturn`, `lo_free_stream`, six `laysel.c` helpers,
    `lo_SkipCharacter`, `hot_FindLastItem`, `LM_ClearContextStream`,
    `HTList_removeObjectAt`, `Hexify`, `il_scale_CI_row`, `jsacf_*`,
    `NET_SetFileSortMethod`); ones whose callers are compiled out moved
    under the same condition (`PRMJ_basetime` `!XP_MAC`, `DumpRegExp`,
    `lo_RedoHistoryForms` `OLD_WAY`, `lo_rl_ReHookupCellStructs`
    `FAST_TABLES`, `lo_process_span_tag` `DOM`, `csstojs.c`
    `ALLOW_IMPORT`, `xp_tracker.c` `BUILD_TRACKER`, `mkutils.c`/
    `mime2fun.c` mail-news, `net_IsHostResolvable` `XP_UNIX`, `bin2hex`
    `SIMPLE_MD5`, the `laysel.c` debug dumps `#if 0`).
  - `csslex.c` (generated, no `.l`): `YY_NO_INPUT`/`YY_NO_UNPUT` and
    `yy_flex_realloc` only when used.
  - Host harness and the 11 `html4*` pages pass.
- The host harness's 1998 code also builds with `-Wall -Wextra` now (was
  `-w`); its 40 warnings fixed, keeping the Mac build warning-free.
  - 64-bit bugs: `hsearch.c` `hcreate` and `mkcache.c`
    `net_OpenCacheFatDB` returned a pointer cast to `int` (could read as
    0); now `!= NULL`. `jscookie.c` passed a 4-byte `PRInt32` as `long *`
    to `JS_ValueToInt32`; now an `int32`.
  - `hostprefix.h`: declares `moz_mkstemp`, and renames `strcasestr`
    after including glibc's, whose `nonnull` let GCC drop `xp_str.c`'s
    NULL check.
  - `int32`/`uint32` passed to `%ld`/`%lu` cast to `long`/`unsigned long`
    (`mkcache.c`, `mkmemcac.c`, `mkutils.c`, `mkhttp.c`); `cvactive.c`
    compares `data_object` as `PRUptrdiff`.
  - Smaller ones: `cdefs.h` `__P` only if undefined; `xp_file.c`
    includes `unistd.h` (`fsync`), drops an unused variable, fixes an
    indent and a sign compare; `mkgeturl.c` drops always-true tests of
    an array and a non-literal format; `mkstream.c` parenthesised
    assignments; `mkformat.c` unused `file_open`; `mkutils.c`
    `encoding_array` only under `XP_MAC` (its only reader); `mkhelp.c`
    `NET_TO_LOWER` cast; `plarena.c` unused `ap`.
  - Host harness passes; Mac build warning-free.
- A floating image (`align=left`/`right`) whose image was already in the
  image cache was never drawn (e.g. `html4audit.html` section 2 on a
  revisit). Without a compositor layout draws floats only on a repaint,
  and the only repaint after layout came from a freshly decoded image
  (`qdimg.c` `IL_RELEASE_BITS`); a cached one doesn't decode. With a
  compositor `lo_FindLineMargins` updates the float's area when it places
  it; without one it now redraws that area (top-level documents only;
  cells draw their own floats). Cached left/right floats and the 11
  `html4*` pages checked in the emulator.
- PICS removed (obsolete; see `unimplemented.md`), which also ends its
  340-byte leak per label. Gone: `lib/libpics`, `include/pics.h`, the
  unused label-finder stream `cvpics.c`, the label check in layout
  (`laytags.c`, `PICS_Init` in `layout.c`), the fake label View Source
  put on its page (`cvcolor.c`), the `about:pics` exception in
  `lm_url.c` and the `browser.PICS.*` default prefs. `lo_PostLayoutTag`
  only did PICS outside the editor build, so it went too. A page with a
  PICS label and the 11 `html4*` pages checked in the emulator.
- `view-source:` URLs gave "did not find a converter or decoder":
  nothing on the Mac registered the `FO_VIEW_SOURCE` converters
  (Netscape did it in `cvmime.c`, which isn't built). `browser.c` now
  registers them: HTML goes through the charset converter and then the
  colouring stream (`cvcolor.c`), anything else is coloured as plain
  text, and the cache variant uses the cache converter. The source shows
  in the current window, titled "Source of: URL", and Back returns to
  the page. View > Page Source (Command-U) opens it for the current page
  (greyed on a source page). Cached and fresh HTML, plain text, a GIF
  and `utf8.html` (characters as on the page itself) checked in the
  emulator.
- A toolbar button could stay drawn in its old state, e.g. Stop lit for
  10-20 s after a page had loaded. An update event redrew the toolbar
  clipped to the update region but recorded each button's new state as
  shown, so a change outside the region was never drawn. The toolbar now
  redraws buttons as last shown and leaves changes to `update_buttons`.
  Ten Page Source/Back cycles and a typed `view-source:` URL checked in
  the emulator.
- Memory leaks in netlib, found with the host harness under ASan
  (LeakSanitizer) and fixed:
  - Every HTML View Source leaked the colouring stream's state and the
    stream it feeds: `net_ColorHTMLComplete` and `net_ColorHTMLAbort`
    (`cvcolor.c`) didn't free them as the other converters do.
  - `NET_FreeURLStruct` never freed seven of the URL's strings:
    `content_name` (every Content-Disposition file name), `etag` (every
    page with an ETag), `transfer_encoding`, `proxy_authenticate`,
    `range_header` (a resumed load), and `destination` and `origin_url`
    (never set here). Each is only ever set to a copy the URL owns.
  - `net_check_for_company_hostname` (`mkhttp.c`) leaked the host name
    on each failed host lookup.
  The harness now registers the View Source converters as the Mac does
  (less the charset converter), has View Source cases (HTML, a 404, plain
  text, a GIF, one stopped part way), and frees its context at exit, so
  all 119 loads run under ASan with no report. The `html4*` pages, plain
  pages and View Source checked in the emulator.
- The host harness's optimised builds (`-O1`, `-O2`, ASan, ASan with
  UBSan) gave 18 warnings that `-O0` hides; all fixed, several of them
  bugs:
  - `mkconect.c`: a host lookup's answer lived in buffers scoped to the
    lookup block, and was read after the block ended (undefined; the
    stack could be reused). The Mac uses this path for every host name.
    The buffers now belong to the enclosing block.
  - `mkcache.c`: the old cache-index check searched the first line of
    the file even when reading it failed (an uninitialised buffer); and
    on Unix, trimming a `.gz` suffix walked back to a pointer that was
    never set when the name came from Content-Disposition.
  - `mkextcac.c`: removing an external cache not in the list read a
    NULL entry and returned an unset value.
  - `h_page.c`: extending a database file ignored failed writes; the
    seek now fails instead of leaving a short file.
  - `mksockrw.c` (Unix trace only): a failed read was echoed with a
    length of -1.
  - The rest needed no fix: `hash_buf.c`'s variables are always set
    before use (now initialised), and Unix-only messages to stderr use
    `fputs`/`fprintf` rather than an unchecked `write`.
  Harness cases pass in every build, with ASan/UBSan reporting nothing;
  a lookup of `localhost` checked under ASan.

- Stricter warnings: `-Wshadow -Wduplicated-cond -Wduplicated-branches
  -Wlogical-op` on every file, and GCC's static analyzer (`-fanalyzer`,
  opt-in with `-DANALYZE=ON`) in the Mac build and the host harness,
  all warning-free. The analyzer's 241 findings were worked through;
  the real bugs among them:
  - Overflows: `NET_EscapeHTML` (`mkutils.c`) sized its output short;
    `cl_build_containment_list` (`cl_comp.c`) grew its layer list in
    bytes, not pointers, so layers nested more than 20 deep wrote past
    it (seen under ASan); `DecodeSoftUpJSArgs` (`lm_supdt.c`) on short
    input; `hk_TagFunctionString` read a byte past the tag.
  - A double free of a JS event in `InitEventObject`; `IL_ViewStream`
    freed its stream on failure while a global still pointed at it.
  - Uninitialised reads: `lm_RestoreLayerState` with no object map,
    `newHTMLDialogStream` when the arena failed, `il_emit_row` (dead
    code removed), `lo_GetNextTextPosition`'s word length, the
    selection bounds in `laydisp.c`.
  - NULL dereferences, mostly on a failed allocation: `<area>` with no
    anchor, a table whose cell array failed, a cell's empty subdoc
    (`lo_EndCellSubDoc` now can't fail), `CL_NewDrawable` (it checked
    the wrong variable), the char-code converter, Nav Center info,
    window events in `lm_win.c`, a failed `<object>` push in
    `layobj.c`, and a NULL referer in `LO_SetLayerSrc`.
  - Leaks: an image's JS event, the HK_TAG hook name on every hooked
    tag, `<area suppress>`'s value, a STYLE attribute when its block
    failed, a form element's name for every later element sharing it
    (each radio in a group after the first), a CSS declaration's value
    and part-built nodes when the parser ran out of memory
    (`csstab.c`), colour-cube tables, `JSS_ResolveDocName`, and the classic
    `p = realloc(p, n)` (URL list, style arrays, JPEG backtrack, CSS
    parser stack).
  - `StyleBufferWrite` (`csstojs.c`) grew by 1 KB at most per write,
    so any longer piece of a style sheet (a long selector) was dropped
    from the converted JavaScript.
  - `INTL_UnicodeToStr` added each character's length to the space
    left instead of subtracting it, so the output was never bounded;
    callers' buffers were big enough, so it never overflowed.
  - Unix-only (host harness): a leak in `XP_MakeDirectoryR` and a
    freed-while-listed cache entry in `CACHE_OpenAllSARCache`.
  Dead code removed from the build rather than fixed: the LDAP
  directory prefs, the 2.0 hotlist and its bookmark utilities, the
  about:document info writer, the mail word-wrapper and the SSL status
  strings (`dirprefs`, `hotlist`, `bkmutils`, `layinfo`, `xp_wrap`,
  `xp_sec`), and the unused `PREF_AboutConfig` debug dump.
  Restructured so ownership is visible: a pref's name is now stored in
  its hash entry (one allocation, freed with it), and the seven copies
  of "free the event unless a JS Event object kept it" are one
  `lm_DropEvent()` in `lm_event.c`. The analyzer runs with
  `analyzer-max-enodes-per-program-point=64`; at the default 8 it
  drops heap stores and reports false leaks. Harness: 119 loads as
  expected in every build, ASan and UBSan included. Emulator: prefs
  load and save, and the test pages draw as before; the JS and CSS
  fixes wait for JavaScript to be turned on.
- `<KEYGEN>` dropped, as the HTML Living Standard did: it is parsed as
  a void element and ignored, so a form with one draws no key-size
  popup and submits no key field. The form type, its element data, the
  SECNAV key-choice stubs and the `challenge`/`keytype`/`pqg`
  attributes are gone; form type 16 stays unused so the type-name
  tables keep their order. See `unimplemented.md`.
- Gopher and FTP, written new (none of the 1998 code):
  - Gopher (RFC 1436), `network/protocol/gopher/mkgopher.c`. Menus are
    drawn straight to HTML in the folder listing's style (not through
    the http-index format), so info lines and links to other servers
    keep their place. Text, HTML, images and downloads load by item
    type; type 7 asks for words with `<ISINDEX>` (or takes `?words` or
    `%09words`); `h` items with `URL:` link out (http, https, ftp,
    gopher, mailto, news only); telnet and tn3270 items become links.
    Bad hosts and ports show as plain text, CR or LF in a selector is a
    malformed URL, and lines are cut at 4 KB.
  - FTP (RFC 959), `network/protocol/ftp/mkftp.c`. Read-only, passive
    only: `EPSV`, else `PASV`, always to the control connection's host
    (a server can't aim the data connection anywhere else). Anonymous,
    or `user:password@` with a login prompt for what's missing or
    refused (three tries). Paths are relative to the login folder
    (RFC 1738; `%2F` for absolute), `;type=a|i|d` works. A file's type
    comes from its extension, else a look at its start (text or binary);
    `SIZE` gives the progress bar its length. A name that is a folder
    is reloaded with a slash. Listings use `MLSD`, falling back to
    `LIST` in the Unix or DOS format (with the year guessed for recent
    Unix dates), and draw as the folder listing.
  - Bugs fixed on the way, confirmed with ASan: the http-index to HTML
    converter (folder listings) never completed or freed its output
    stream, so the page never finished; it leaked its object, each
    entry's type and the parser's base URL, wrote server-supplied names
    into the HTML unescaped, unescaped links twice, and could read past
    a short date. The http-index parser shifted its buffer with an
    overlapping `memcpy`, read a byte past it after a closing CR, and
    took a whole buffer of LF-ended lines as one line. The "Directory of"
    string opened a second `<PRE>`.
  - Tests: `claude/tools/gophersrv.py` and `ftpsrv.py`, run by
    `check.sh`; 155 loads as expected in every harness build. Emulator:
    a Gopher menu, text, search, image; FTP listings over MLSD and Unix
    LIST, a redirect to a folder, a link from a listing, and a 300 KB
    download saved byte for byte.
- `nethelp:` and NetHelp removed (`mkhelp.c`, `mkhelp.h`, `xp_help.h`,
  `stubhelp.c`, the `FE_GetNetHelp*` and help-map declarations, the
  context's `pHelpInfo`). Nothing could open help: `nethelp:` URLs were
  turned into a request for a help-map format no converter handled, so
  they failed and leaked the parsed topic, and the map parser (with an
  overlapping `memcpy`) was unreachable. `nethelp:` is now an unknown
  scheme; JavaScript's `onhelp` event reports `about:blank` as before
  when there was no topic. The `FO_*HELP_MAP_FILE` and URL-type numbers
  stay as they were, so the other values don't shift.
  - Found on the way, with ASan: when a host didn't resolve, the
    "www.….com" retry overwrote the first error message without freeing
    it, and the retry's own failure did the same (`mkhttp.c`).
  - Unknown schemes are now "Location (URL) is not recognized" (as in
    Firefox) instead of being loaded as `http://www.<scheme>:<rest>.com/`.
    Text starting with a scheme (RFC 3986 syntax) that isn't `host:port`
    counts as one, also when typed in the address field (which used to
    put `http://` before anything without `://`, so typed `about:`,
    `mailto:` or `javascript:` URLs broke). A known scheme with no
    loader here (`about:`, `news:`, `mailbox:`) gave an assertion
    failure and now gives the same alert.
  - Tests: `nethelp:topic` and `about:blank` cases; 157 loads as expected
    in every harness build. Mac build warning-free; analyzer clean.
    Emulator: typed `nethelp:topic` and `about:blank` give the alert, and
    `10.0.2.2:8000/bg.html` still loads.
- `about:blank` loads as an empty HTML page, as the URL Standard has it
  (`about:` in any case, path exactly `blank`, any query or fragment);
  other `about:` URLs are "not recognized". Tests: `about:blank`,
  `about:blank#top` and `about:foo` cases; 159 loads as expected in every
  harness build. Mac build warning-free; analyzer clean. Emulator: typed
  `about:blank` shows a blank page with "Document: Done".
- A left or right float (`<img align=left>`) that comes after text on a
  line, followed by `<br clear=…>`, was drawn over that line, for real
  images and broken-image placeholders alike. Such a float waits for the
  next line; `<br clear>` placed it at the current line's y before
  breaking. Floats are now placed after the break and before the clear
  (also for CSS `clear`, relayout, multicolumn and the end of the
  document), so the float starts on the next line and the clear moves
  below it. `<br>` without `clear` read an uninitialised `clear_type`.
  Emulator: `<br clear=left|right|all>` after mid-line floats (sized,
  unsized, broken, in a list) and the HTML 3.2 test page lay out
  correctly. Mac build warning-free; analyzer clean; 159 loads as
  expected in every harness build.

## Milestone 2: HTTPS

- **Step 1: BearSSL in the builds.** BearSSL 7bea48e (2026-04-06, the
  newest upstream, the same as elinks68k's) is in `modules/bearssl`,
  with `VENDOR.txt` listing what was copied and changed.
  - Mac: its own `bearssl` library, `-O2`, not position-independent
    (PC-relative calls break between Retro68 code segments). Linked
    into NetScorch since step 4.
  - Host harness: `hostbearssl`, with the 64-bit, x86 and unaligned
    paths turned off so Linux runs the 68k's code.
  - Made warning-free under our flags and both analyzers (Mac GCC 16,
    host GCC 13): redundant branches in the T0-generated parsers,
    shadowed names, a `memcpy` that may overlap, unchecked curve IDs in
    the generic EC code, and a loop bound in `aes_ct64_cbcdec.c` the
    host analyzer couldn't prove.
  - Tests: Mac, Mac analyzer, host and host analyzer builds
    warning-free; check.sh passes; upstream's `test_crypto all`,
    `test_x509` and `test_math` pass under ASan/UBSan with the 68k
    code paths.
- **Step 2: trust anchors.** `network/ssl/tlsroots.c` holds the 113
  roots of curl's extract of Mozilla's store (data as of 9 Dec 2026,
  from curl's GitHub mirror, bagder/ca-bundle `d6e39ff`, as curl.se
  wasn't reachable), as BearSSL trust anchors with each root's name as a
  comment; `tlsroots.h` declares `NET_TLSRoots` and `NET_TLSRootCount`.
  - `network/ssl/mkroots.sh [BUNDLE.pem]` regenerates it: it downloads
    curl.se's `cacert.pem` and checks its SHA-256 (or takes a saved
    bundle), builds BearSSL's `brssl` with the host's cc, runs `brssl
    ta`, then builds `rootcheck.c` against the new file and verifies
    every certificate in the bundle with BearSSL's X.509 checker. About
    20 s.
  - Roots: 74 RSA (2048 and 4096 bit), 39 EC (P-256, P-384, P-521);
    none expires before 2028. 51 KB of constant data, which Retro68
    puts in the data area, not a code segment.
  - Tests: rootcheck passes, and fails (error 62, not trusted) with one
    key byte changed; the file is warning-free with the Mac compiler,
    our flags and `-fanalyzer`; a test app linked with it builds. In
    the browser since step 4.
- **Step 3: the random pool.** `network/ssl/tlsrand.c`: inputs go into a
  running SHA-256 hash, each framed with a counter and its length, and
  credited with an entropy estimate (capped at 256 bits). Output comes
  from an HMAC-DRBG reseeded from the hash before every request, and is
  refused until 128 bits are credited: no entropy, no TLS.
  - Seed file: "Random Seed" in the application's folder on the Mac
    (`xpRandomSeed`; `~/.netscape/random_seed` on Linux). A whole
    32-byte file is credited 256 bits and replaced at once on loading,
    so a crash can't make the next run reuse it; a short or long one is
    mixed in but not trusted. A new one is written at quit, only from a
    ready pool.
  - Time: Retro68's `time()` turned out to be the Mac's local time, not
    UTC as the plan said, so BearSSL is now built with no clock on both
    sides (and no system random source on Linux, as on the Mac); the
    glue will set each check's time in UTC. Without it, checks fail.
  - The Mac app doesn't call the pool yet: its entropy sources and the
    seed file's load and save come in step 6.
  - Tests: new `randhost` in check.sh, 25 checks with the real XP_File
    layer: credit and its cap, refusal when unready, output depending on
    every input (and only on them), input framing, and the seed file's
    load, replacement, rejection and saving. Each guarded line was
    broken in turn and a check failed. Clean under ASan/UBSan; Mac
    (engine flags and `-fanalyzer`) and host analyzer builds
    warning-free; check.sh passes.
- **Step 4: the netlib glue.** `network/ssl/tlsio.c` puts TLS under
  netlib as an NSPR I/O layer on the socket, so mkhttp reads and writes
  as before. The record pump never blocks: when the socket would, netlib
  waits as it does without TLS, and records left unsent go out on the
  next call (PR_Poll's too, as the Mac's poll doesn't ask to write).
  - mkhttp has a new handshake state after the connect, so the
    handshake is driven by socket readiness rather than a busy loop.
    TLS 1.2 only, BearSSL's full client suites less 3DES (Sweet32), SNI
    on, name and date checks against the built-in roots; each check's
    time is UTC (on the Mac, the clock less the Map control panel's
    offset, `FE_UTCTime` in posix68k.c); BearSSL is seeded from
    `NET_RandBytes`, and with no entropy https is refused.
  - Errors have their own messages, naming the host and BearSSL's
    error: untrusted, wrong name, expired or not yet valid, bad
    certificate, server too old, no randomness, other failure.
  - https through a proxy uses a CONNECT tunnel. Bugs fixed on the way,
    each seen at runtime first: the manual proxy setting sent https
    URLs to the proxy in the clear (`GET https://...`); the proxy's
    reply to CONNECT was shown as the page, since the tunnel only ended
    at end of file; headers in that reply (Set-Cookie and others) were
    applied to the https site (now only Proxy-Authenticate is read, for
    the proxy login); a refused tunnel (non-2xx, or a cancelled login)
    now gives "unable to connect to proxy"; the CONNECT line ended in a
    bare LF. Two leaks on the path (the tunnel host, the SOCKS pref in
    mkconect), found by ASan.
  - Host harness: prshim gained NSPR's I/O layers; nethost `-a CA.der`,
    `-n` (empty pool), `-T SECS` (clock), `-x` for https;
    `mkcerts.sh` makes a test CA and RSA, ECDSA, wrong-name and
    self-signed servers for each run (no key committed); modsrv serves
    TLS on four more ports and acts as a CONNECT proxy, with a login
    and a cookie that must be ignored. 33 new loads in check.sh: good
    RSA and ECDSA, chunked, gzip, POST, 404, kept-open connections,
    server close and reset, expired and not yet valid, wrong name,
    self-signed, no entropy, and the tunnel cases. A `-DSTRESS=ON`
    build moves 1-7 bytes and blocks every third call: every TLS load
    matches.
  - Also fixed: a format-truncation warning in csshost seen only in the
    ASan build.
  - Cookies now ignore the port (RFC 6265): one set by a site on one
    port was not sent to the same site on another (seen at runtime:
    plain 8091 to https 8092). Hosts are stored without the port, and
    ports are dropped from those in an older cookie file as it's read.
    A check.sh case covers it.
  - Tests: check.sh passes (182 loads) in the plain, ASan/UBSan and
    stress builds; host analyzer, Mac and Mac analyzer builds
    warning-free. https on the Mac waits for step 6's entropy sources
    (until then it says there's no randomness).
- **Step 5, the certificate error page:**
  - A certificate error on a page or frame now shows a page in place of
    the alert: what's wrong (the same text as the alert), the Mac's
    clock for an expired certificate, the risk, a "Load the page
    anyway" link, and in small type the error number and the
    certificate's SHA-256 fingerprint. Images and downloads keep the
    alert, and only the page itself offers to load anyway. The page
    isn't cached.
  - Loading anyway trusts that exact certificate (its SHA-256) for that
    host name, whatever the port, until NetScorch quits; nothing is
    saved. Another certificate for the same host gets the page again.
    A weak key (error 60) is never overridable, and its page has no
    link.
  - BearSSL's own checker can't be overruled for an expired
    certificate (it stops before reading the key), so a small X.509
    class wraps it: it passes every call on, also decodes and hashes
    the server's certificate, and on an overridable error for a trusted
    certificate gives BearSSL that certificate's key.
  - The link is `about:tls-continue?TOKEN`: a one-time random token
    standing for the URL, kept for the last four pages, so no page can
    make a link that skips the check or loads another URL. A used or
    unknown token says the link has expired. A POST loaded anyway is
    sent again as a GET.
  - Tests: nethost `-k` follows the link; pages are summed with the
    token and fingerprint masked. New cases: self-signed and wrong-name
    pages, the image alert, load anyway, still trusted afterwards, a
    used link refused, and another certificate for the same name.
    check.sh passes (188 loads) in the plain, ASan/UBSan and stress
    builds; host analyzer, Mac and Mac analyzer builds warning-free.
    The page can't be seen on the Mac until step 6.
- **Step 6, on the Mac (in progress):**
  - Entropy (`cmd/macfe68k/rand68k.c`): at start the saved seed plus
    Microseconds, TickCount, the date, free memory, a stack address and
    the mouse, with no credit. Each event is mixed in with Microseconds:
    clicks and keys get 2 bits, a mouse move to a new spot on a new tick
    1 bit, the rest none. Received network data mixes in Microseconds,
    no credit (NSPR `macsockotpt.c`). The seed is saved at quit. A first
    run needs about 13 s of mouse movement or 64 clicks and keys.
  - Tested in the emulator (Quadra 650, uncapped) against the host
    harness's servers under the name `nstest.lan` (test.md, HTTPS in the
    emulator): no randomness gives the alert; then the untrusted, wrong
    name, self-signed and expired pages are right, with fingerprints
    matching OpenSSL; load anyway works for RSA and ECDSA; the seed file
    is written and a relaunch needs no mouse movement.
  - Times for "Load the page anyway" (a full handshake plus the page;
    2 s polling, so rough): Quadra 650 at 33 MHz, 5.4 s RSA and 7.2 s
    ECDSA; IIci at 25 MHz, 20 s RSA and 26 s ECDSA. The error page itself
    takes about 9 s and 14 s.
  - The IIci at first showed every certificate as not yet valid: its
    clock read about 60 days wrong. Not a NetScorch bug: basilisk68k's
    `CLKNOMEM` cleared D0, so `ReadLocation` got garbage for the time
    zone on the IIci ROM. Fixed in basilisk68k (its `completed.md`,
    "`CLKNOMEM` leaves D0 alone").
  - Trusted Certificates folder: certificates in `:Trusted Certificates`
    beside the app are trusted as well as the built-in roots, read once
    at start (`cmd/macfe68k/trust68k.c`; the folder is made if missing).
    Shared loader `network/ssl/tlstrust.c` (`NET_TLSAddTrusted`): DER or
    PEM (Mac CR, LF or CRLF line ends; several certificates per file;
    keys and other PEM objects skipped). A CA certificate trusts what it
    signs; any other is trusted directly, for its own key and subject,
    and the name is still checked. At most 64 certificates, 64 KB per
    file; files with none are skipped silently. nethost `-a FILE` uses
    the same loader and can repeat.
  - Tested in the emulator (Quadra 650, uncapped) with the test CA (PEM,
    CR line ends) and the self-signed certificate (DER) in the folder:
    RSA, ECDSA and self-signed pages load with no error page; wrong name
    and expired still show it. A deleted folder is made again at launch.
    New check.sh cases: CA with CR line ends, a server certificate
    trusted directly (its CA's other pages still refused), a PEM with a
    key in it, and a key alone (no certificate).
  - Real HTTPS sites not tried: this sandbox has no internet or DNS.
  - Host check.sh passes (193 loads) in the plain, ASan/UBSan and stress
    builds; host analyzer, Mac and Mac analyzer builds warning-free.
- **Step 7, session resumption and connection reuse:**
  - Connection reuse already worked over HTTPS: mkhttp.c keeps up to 4
    kept-open connections (`http_connection_list`), and check.sh's
    kept-open cases cover https.
  - Session resumption (`network/ssl/tlsio.c`): the last 8 servers'
    sessions (session ID; BearSSL has no tickets) are kept until quit,
    keyed by lowercased name and port. A new connection offers the
    cached session; if the server declines, BearSSL does a full
    handshake. A failed handshake drops the entry. Resuming skips the
    certificate check, which is safe because the key is per name and
    port and "load anyway" lasts until quit anyway.
  - Waiting: a page's images open their connections at once, so before
    this each paid for a full handshake. Now a connection whose server
    has another connection part-way through a full handshake waits
    (`tls_poll` reports nothing ready) and then resumes that session.
  - Bug found by the stress build: on a resumed handshake the client
    sends the last flight, and a partial write left netlib waiting for
    a read that never came. `tls_poll` now reports readable while the
    handshake still has data to send.
  - Tests: modsrv `/tls` answers `full`, `resumed` or `plain`. nethost
    `-P N` loads N URLs at once. Cases: a second connection resumes,
    and three at once to a new server give one full and two resumed.
    check.sh passes (198 loads) in the plain, ASan/UBSan and stress
    builds; the Mac build is warning-free.
  - Measured on the IIci (capped), slashdot.org replayed (the page and
    a CSS file and two images from a.fsdn.com), empty cache, from the
    first handshake to the last request. Before: 4 full handshakes
    (about 18 s each, one after another), 56 s. After: 2 full and 2
    resumed (8 s and 4 s), 30 s.
- **Step 8, the secure mark, mixed content, secure cookies and the SSL
  proxy:**
  - Secure mark: mkhttp.c sets the history entry's `security_on` from
    the new `NET_TLSSecure()` (tlsio.c), which is true only for a
    verified connection. A page loaded with "load anyway" past a
    certificate error is not secure; the session cache keeps that
    `overridden` flag, so a resumed session carries it too.
  - Padlock (`cmd/macfe68k/browser.c`): an 8x10 padlock at the left of
    the status strip when the top page's own history entry is secure and
    `XP_GetSecurityStatus` says nothing on it is insecure. A plain
    frameset holding secure frames shows no padlock.
  - Mixed content (`lib/layout/layimage.c`, `laycss.c`): an `http:`
    image (including BODY and block backgrounds) on an HTTPS page
    still loads, but `lo_NoteInsecureContent` drops the page's mark
    from high to low, so the padlock goes and stays gone when going
    back to the page. Netscape's broken-padlock "insecure image" icon
    substitutions are gone. Stylesheets were first treated the same;
    now they are blocked (next entry).
  - Security dialogs (`modules/security/freenav/navstubs.c`): the
    1998 "entering/leaving a secure page" alerts are gone. The only
    one left asks before an `http:` form POST from a secure page
    (`XP_TLS_INSECURE_POST`), as browsers do today.
  - Cookies (`network/protocol/http/mkaccess.c`): attributes are now
    parsed one by one, so `secure` inside another attribute's value no
    longer marks a cookie secure. A `Secure` cookie is refused from an
    `http:` page and not sent over `http:`. `__Secure-` and `__Host-`
    prefixes are enforced (Secure; `__Host-` also no Domain, Path `/`),
    and an `http:` page can't set a cookie that would shadow a secure
    one (RFC 6265bis).
  - SSL proxy: Preferences > Proxies has an HTTPS proxy and port
    (`network.proxy.ssl`, `network.proxy.ssl_port`), which netlib
    already read.
  - Bug found testing the proxy: an `https:` URL through a proxy reused
    a kept-open plain connection to that proxy and was sent in the
    clear (`GET https://...`). The "never reuse" check read
    `use_proxy_tunnel` before it was set, and the cache key's secure
    flag was set only without a proxy. Now the key for https through a
    proxy is the proxy plus the site's host and port, it is always
    marked secure, and a reused tunnel skips the CONNECT.
  - Tests: nethost prints " secure" after a secure page; check.sh
    cases for leaving a secure page, the cookie rules (modsrv
    `/cookies?c=`) and the proxy reuse (404 without the fix). Test
    pages `secure.html`, `mixed.html`, `mixedbg.html`, `mixedcss.html`
    with modsrv on 8001 (plain) and 8443 (TLS as a.fsdn.com). In the
    emulator (uncapped): padlock on the secure page, none on the three
    mixed pages or after going back; the http form asks, the https one
    doesn't; with the HTTPS proxy set NetScorch sends `CONNECT
    a.fsdn.com:8443`. check.sh passes (212 loads) in the plain,
    ASan/UBSan and stress builds; the Mac build is warning-free.
- **Mixed stylesheets blocked; redirected stylesheets fixed:**
  - An `http:` stylesheet (LINK or `@import`) on an HTTPS page is not
    fetched at all (`lo_IsInsecureContent` in `layimage.c`, checked in
    `laycss.c`'s `lo_css_fetch`), as the mixed-content spec and every
    current browser do: a tampered sheet can restyle or hide a secure
    page's text. One that reaches `http:` through a redirect is fetched
    but dropped (`lo_css_exit`). The padlock stays on, as nothing
    insecure was used. Images still load and drop the padlock.
  - Bug found by the test (from 1998, `mkhttp.c`): a missing pair of
    braces after `if(!CE_URL_S->preset_content_type)` cleared the
    preset type on every redirect, so a redirected stylesheet took the
    301's `text/html`. The sheet was then shown as the whole page (an
    https redirect) or tripped `cvchunk.c`'s assertion (http). Every
    redirected stylesheet was affected; CDNs do redirect them.
  - Tests: nethost `-y TYPE` loads the next URL with its type preset,
    as layout fetches a sheet; a new check.sh case redirects one (was
    `text/html`, now `text/css`). `mixedcss.html` now has a plain
    sheet, one through an https redirect (both would turn text red)
    and a secure one (green). In the emulator (uncapped): both plain
    sheets blocked, the secure one applied, padlock on; a redirected
    sheet on a plain page applies. check.sh passes (213 loads) in the
    plain and ASan/UBSan builds; the Mac build is warning-free.
- **Fix: opening an image directly hung the Mac** (`modules/libimg/src/if.c`).
  - Opening a JPEG's own URL (not one inside a page) froze the guest on
    "Reading file...". The image document asks for
    `internal-external-reconnect:...`, which starts with `i`, so
    `IL_GetImage` checks it against the built-in icons first
    (`il_internal_image`).
  - That loop ran `i` up to the table's length but read
    `il_icon_table[i<<1]`, past the end. With that undefined behaviour,
    GCC dropped the bound altogether: the code scanned memory for a
    matching hash and never stopped (PC sampled at the loop, guest
    0x24065F2). It now stops at half the length: the table holds
    (hash, icon) pairs.
  - Tested in the emulator (Quadra 650, uncapped): baseline and
    progressive 320x240 JPEGs open directly in about 2.6 s, from the
    network and from the cache. A 4000x3000 JPEG shows the "out of
    memory" alert (it needs about 36 MB decoded); after OK, the app
    carries on. Mac and Mac analyzer builds warning-free.
- **Images opened on their own are capped at 1024x768**
  (`modules/libimg/src/if.c`, `if.h`, `ilclient.c`, `jpeg.c`,
  `external.c`). A big photo opened directly used to be decoded at full
  size, about 2 bytes a pixel, so a 4000x3000 JPEG needed about 24 MB.
  - An image opened on its own is now scaled down to fit inside
    `IL_VIEW_MAX_WIDTH` x `IL_VIEW_MAX_HEIGHT` (1024x768), keeping its
    shape (`il_view_fit`, called from `il_size`). Smaller images are left
    alone. The window title still gives the real size ("JPEG image
    4000x3000 pixels"). Images inside pages are not capped.
  - Such images get their own container (`is_view`), so a page showing
    the same image keeps its full-size copy. The viewer's fake page now
    asks for the image by its `internal-external-reconnect:` URL too, so
    it shares the capped container rather than loading the image again
    at full size.
  - `il_jpeg_view_scale` also asks libjpeg to decode JPEGs at 1/2, 1/4
    or 1/8 (the most it can while still covering the capped size), but
    `IDCT_SCALING_SUPPORTED` was off, so this did nothing until the
    progressive fix below turned it on.
  - Limit: a huge progressive JPEG still ran out of memory (fixed next).
  - Tested in the emulator (Quadra 650, uncapped): 1600x1200 and
    4000x3000 JPEGs and a 2000x1500 GIF opened directly all show at
    1024x768 with their real size in the title, in 2-5 s. The same 1600x1200 JPEG in
    a page stays full size, before and after the viewer opens it. The
    4000x3000 progressive JPEG shows the out-of-memory alert and the app
    carries on after OK. Mac and Mac analyzer builds warning-free.
- **Huge progressive JPEGs opened on their own no longer run out of
  memory** (`jpeg/jmorecfg.h`, `jdmaster.c`, `jdcoefct.c`;
  `modules/libimg/src/jpeg.c`, `if.h`).
  - A progressive JPEG keeps every 8x8 block's 64 coefficients (128
    bytes) until its last scan: 36 MB for 4000x3000, at any output size.
  - `IDCT_SCALING_SUPPORTED` is now on, so libjpeg really decodes at
    1/2, 1/4 or 1/8 when asked. Only the image viewer asks.
  - When a multi-scan image is decoded scaled down, `jdcoefct.c` stores
    only the top-left KxK coefficients of each block (K = 8/scale), which
    are all a KxK output needs, plus a 64-bit map of which of the others
    are nonzero (refinement scans need that to read the data). Blocks are
    unpacked into a full block for the decoder and the IDCT. 128 bytes a
    block become 40, 16 or 10.
  - For multi-scan images `jdmaster.c` no longer scales chroma up through
    the IDCT, so every component has the same scale and layout; chroma is
    upsampled instead (slightly softer colour edges at 1/4 and 1/8).
  - The viewer then picks the scale: as before, the most reduction that
    still covers 1024x768; for a multi-scan JPEG, reduced further until
    its coefficients fit `IL_VIEW_MAX_COEF_BYTES` (6 MB). A 4000x3000
    progressive JPEG is decoded at 1/4 (1000x750, 4.6 MB) and shown at
    that size.
  - Images in pages are unchanged (never scaled, full storage).
  - Host tests (libjpeg built with ASan/UBSan, against the old code with
    scaling turned on): unscaled and baseline decodes identical; scaled
    grey and 4:4:4 progressive at 1/8 identical (only the DC is used);
    other scaled progressive decodes close (22-48 dB against the old
    output, worst for a synthetic 4:2:0 colour checkerboard, by eye only
    slightly softer colour edges); feeding the data 333 bytes at a time
    gives the same output. 4000x3000 progressive: 36.1 MB before, 11.4 /
    4.6 / 2.9 MB at 1/2 / 1/4 / 1/8.
  - Tested in the emulator (Quadra 650, uncapped): the 4000x3000
    progressive JPEG opens in 13 s (it used to show the out-of-memory
    alert), titled "JPEG image 4000x3000 pixels"; 1600x1200 progressive
    and baseline, 4000x3000 baseline and a 1013x757 4:2:0 progressive
    JPEG all right; the 1600x1200 JPEG in a page stays full size. Not
    timed on the IIci. Mac and Mac analyzer builds warning-free.
- **Exit test passed (Dec 2026)**, Quadra 650 uncapped, AppleBridge loop:
  - Test CA (`mkcerts.sh DIR nstest.lan`, plus one signed with `openssl
    ca -startdate 20250101000000Z -enddate 20250201000000Z` for expired)
    in `:Trusted Certificates`; `nstest.lan` in the Hosts file; modsrv on
    8001 and TLS on 8443 (RSA), 8444 (ECDSA), 8445 (wrong name), 8446
    (self-signed), 8447 (expired).
  - RSA and ECDSA pages load with the padlock. Wrong name, self-signed
    and expired each get their own error page, and modsrv sees no request
    from them; the expired one shows the Mac's clock in UTC, correctly.
    "Load the page anyway" on the expired one loads it, images too, with
    no padlock.
  - Cookies (modsrv's log of the Cookie header): `sec=1; Secure`, set
    over HTTPS, is sent over HTTPS only (`site=1; sec=1` there, `site=1`
    over plain HTTP); `insec=1; Secure`, set over plain HTTP, is dropped.
  - Real sites: the 11 sites on the test list, recorded again by
    netscorch-webtest (run 50908956492, after its recorder sent CONNECT's
    200 before making the leaf certificate, giving "not yet valid", and
    missed intermediates sites leave out) and replayed with `replay.py`:
    all load with the padlock in 2-6 s, no crashes. emaculation, phoronix
    and gametechwiki recorded Cloudflare's challenge page and eBay its
    bot-block page. What they show wrong (PNGs, UTF-8, YouTube mostly
    blank, retrogametalk's logo twice) is milestone 3's.

## Milestone 3: The modern web, readably

- **CSS Stage 1: native parser and cascade.** Style sheets used to be
  turned into JavaScript Style Sheets and run in mocha, so with
  JavaScript off no CSS applied at all. Now:
  - `lib/libstyle/css1tok.c`, `css1.c`, `css1prop.c`: a tokenizer and
    parser following CSS 2.2 section 4 (comments, escapes, `<!--`/`-->`,
    error recovery that skips bad declarations, rules and at-rules), the
    CSS1 selectors (type, class, id, descendant, `:link`, `:visited`,
    `:active`, grouping; `:first-line`/`:first-letter` are parsed and
    wait for Stage 2; a selector with anything newer is dropped whole),
    `!important`, shorthands expanded into the longhands layout reads,
    values checked against each property's grammar, `@import` and
    `@media` (`all`/`screen` and media queries on width and height).
    Rules are indexed by their rightmost id, class or tag. Class lists
    match word by word.
  - Cascade: matching rules applied in source order with priority =
    importance + specificity, the `style` attribute above ids. The
    style stack (`stystack.c`) runs it when a tag is pushed; layout reads
    the same `StyleStruct` names as before.
  - `lib/layout/laycss.c`: `<STYLE>` (`type` absent or `text/css`,
    `media` honoured) is parsed at its end tag with no layout block.
    `<LINK rel=stylesheet>` and `@import` are fetched through netlib
    while layout is blocked; imports depth first, cycles and more than 8
    levels skipped, 512 KB per sheet at most, a failed fetch leaves the
    sheet out. URLs resolve against the sheet's own URL.
  - All JSSS code is gone (`csstojs.c`, the generated `csslex.c`/
    `csstab.c`, `jssrules.c`, `libstyle.c`, `document.tags`/`classes`/
    `ids` in mocha).
  - Fixed on the way: `lo_RelayoutCell` (`laytable.c`) popped one entry
    off the style stack after reflowing a cell, left from the old
    relayout that replayed the cell's tags and pushed a dummy for it.
    Reflow pushes nothing, so it popped a live entry: for a CSS float
    (drawn as a one-cell table) that was the float's own, still in use
    by the pop that closed the table, and NetScorch hung
    (`css1/6-layout.html`). Found by tracing entries with `fntrace.py`.
    A GCC analyzer false positive in `layscrip.c` (a leak through
    `top_state`) went away when the SCRIPT data setup moved into
    `lo_NewScriptData`.
  - Tests: `csshost` in the host harness, 184 checked lines
    (`csscases.txt`), also under ASan/UBSan; nethost still 159 loads as
    expected. Mac build warning-free; analyzer clean. Emulator:
    `css1/1-selectors.html` all green but `:first-line`/`:first-letter`;
    pages 2 to 7 load (2 s to 7 s on the fast setting) and apply what
    layout can draw; what it can't is Stage 2 in `plan.md`.
  - Not done (by design or for later): no quirks mode; `rem`, `inherit`
    and `calc()` are dropped (not CSS1); `:hover` never
    matches; `rgba()`/`hsl()` rejected; `html` selectors don't match
    (tags before the first sheet aren't pushed); alternate style sheets
    ignored.
- **CSS Stage 2: block backgrounds and sizes.**
  - `background-color` on a block (P, DIV, H1–6, ADDRESS, BLOCKQUOTE,
    PRE, CENTER, or `display:block`) now gets the one-cell table box and
    fills the full line width less margins (`laytags.c`,
    `lo_is_block_box`, `lo_style_has_bg_color`).
  - CSS `width`/`height` on a box are the content size; the table adds
    padding and borders. Floats without a width still shrink to fit.
  - `transparent` (set by the `background` shorthand) no longer paints
    the cell black: the old black bars under `no-repeat`/`repeat-y`
    images (`laytable.c`).
  - Inline `background-color` (a SPAN) is drawn (`qdfe.c` draw_text).
    Two cache bugs hid it: `lo_FetchTextAttr` ignored `no_background`
    when matching cached attrs, and the box code set `no_background` on
    a shared cached attr after fetching it.
  - Cell text no longer paints the cell colour over background images
    (`laycell.c`).
  - CSS `width`/`height` size images, beating the HTML attributes; an
    image's width no longer resets the line to the left edge.
  - Tests: build and analyzer warning-free, check.sh passes; css1 pages
    1–7 and index.html checked in the emulator.
- **CSS Stage 2: fonts.**
  - `font-family` is drawn (`qdfe.c` set_font): the first usable entry
    of the list wins. Generic families map to the user's proportional
    font (`serif`, `cursive`, `fantasy`), Helvetica or else Geneva
    (`sans-serif`, `system-ui`, `-apple-system`) and the user's fixed
    font (`monospace`). Arial, Times New Roman and Courier New map to
    Helvetica, Times and Courier. Other names are looked up with
    GetFNum. Results are cached (8 lists), and the cache is cleared when
    Preferences change the fonts.
  - `font-weight`: numbers, `bolder` and `lighter` follow CSS Fonts 4;
    600 and up draws bold (QuickDraw has no light or black). The
    starting weight comes from the bold bit, so `lighter` inside `<b>`
    works.
  - `oblique` draws as italic (QuickDraw's italic is a slanted roman).
  - `font-variant: small-caps` (new `LO_FONT_SMALLCAPS` bit): the front
    end draws and measures lowercase letters as capitals at 70% size
    (`qdfe.c` sc_text). Lowercase means "UppercaseText changes it", so
    accented letters work too.
  - Tests: build and analyzer warning-free; `css1/2-fonts.html` (line 6
    now mixes bold and accented letters) checked in the emulator.
- CSS Stage 2: line-height.
  - Each line box now gets the CSS leading (line-height minus the font's
    line height), half above and half below, when the line is flushed
    (`layout.c` lo_apply_leading). Before, the whole difference went
    above the first line only. Negative leading is allowed.
  - Removed the old `#if 0` line-height code in `layout.c`.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/4-text.html` items 15 and 16 space every line 30 px apart in
    the emulator; fonts, layout and index pages unchanged.
- CSS Stage 2: word-spacing, letter-spacing, overline.
  - `letter_spacing` and `word_spacing` (pixels) are new text attribute
    fields, inherited through the font stack (`laytags.c`
    lo_set_text_spacing; em uses the element's own font). The Mac front
    end applies them with QuickDraw CharExtra/SpaceExtra inside sc_text
    and clears them after, so the status bar and location field stay
    normal. Negative values work.
  - `text-decoration: overline` sets the new LO_ATTR_OVERLINE; the front
    end draws a rule at the top of the ascent.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/4-text.html` items 1-4 checked in the emulator; selectors,
    fonts, colour and index pages unchanged.
- CSS Stage 2: margins.
  - Vertical margins collapse: a top margin meeting the previous
    block's bottom margin takes the larger; a negative one is added
    (`laytags.c`). Before, the top margin replaced the bottom one.
  - `margin-left: auto` on a block with a width centres it (both auto)
    or pushes it right (left only).
  - Percentages (margins, padding, width, text-indent) are of the
    containing block (the space between the current margins); before
    they used the element in progress, with integer division
    (`laystyle.c` LO_AdjustSSUnits).
  - `body` margins replace the page's built-in 8px margin instead of
    adding to it.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/5-box.html` (boxes 3, 4, 5, 20) plus probe pages for
    collapsing, auto margins and body margins 0 and 30 checked in the
    emulator; selectors, layout and index pages unchanged.
- CSS Stage 2: vertical-align on inline text.
  - The text attributes carry a mode and pixels (`LO_VALIGN_*` in
    `lo_ele.h`), set for inline elements (`laytags.c`
    lo_set_vertical_align, using the parent font's metrics); a block
    inside resets it. HTML SUB and SUP keep their own handling; images
    and table cells already had theirs.
  - When a line is finished, `layout.c` lo_apply_vertical_align raises
    or lowers each text element (sub, super, lengths, %, text-top,
    text-bottom, middle), grows the line to fit, then puts top and
    bottom at the line's edges. Line-height leading is added after.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/4-text.html` item 5 plus a probe page (12px spans in 36px
    text, every mode) checked in the emulator; selectors, layout and
    index pages unchanged.
- CSS Stage 2: `display: inline` and `display: list-item`.
  - A P or DIV styled `display:inline` lays out like SPAN: `laytags.c`
    lo_LayoutTag skips the tag's own handling (breaks and paragraph
    spacing) on the start tag, marks the style with STYLE_INLINE_BOX,
    and skips the end tag's handling when it closes that box.
  - `display:list-item` is now a block box (line break, margins) with
    a marker placed by lo_place_list_marker after the margins are set,
    using `list-style-type` (disc by default; none hides it; numbers
    count on the enclosing list). It no longer opens a whole list with
    its extra indent. LI keeps its own bullet.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/6-layout.html` items 10 and 11 checked in the emulator;
    selectors, text, box and index pages unchanged.
- CSS Stage 2: borders, padding and margins on inline elements.
  - An inline element (SPAN, B, A and the like, or `display:inline`;
    not floated) no longer becomes a table, which broke the line. Its
    left margin, border and padding move the text along when it starts,
    and the right ones when it ends (`laytags.c` lo_begin_inline_box,
    lo_EndInlineBox called from `laystyle.c`). Width, height,
    text-indent, text-align and top and bottom margins and padding no
    longer apply to it, as CSS says.
  - The text attributes carry the border widths, style, colour and
    padding (`lo_ele.h` box_*). lo_AppendToLineList marks the box's
    first and last text (LO_ELE_BOX_FIRST/LAST). The front end
    (`qdfe.c` draw_inline_box) fills the padding with the background
    and draws the border round each piece, with the sides only on the
    first and last, bridging the spaces between pieces of a line.
    Like other browsers, the border doesn't make the line taller.
  - A block inside an inline box drops the box. Nested boxes with
    their own borders show only the inner one where they share text.
  - The border drawer no longer skips a corner pixel on a side with no
    border.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/5-box.html` items 19 and 21-23 plus a probe page (nested
    bold, vertical padding, text-align and margin-bottom on a span)
    checked in the emulator; selectors, text, layout and index pages
    unchanged.
- CSS Stage 2: per-side border styles and colours on blocks.
  - A box table keeps each side's style and colour (`lo_ele.h`
    border_side_style/border_side_color, filled from the table's own in
    `laytable.c`, then from border-top-style, border-left-color and the
    like in `laytags.c` lo_set_side_borders).
  - Border defaults now follow CSS (`laytags.c`
    lo_resolve_side_widths): a side with no style, or `none` or
    `hidden`, has no border whatever its width (it used to draw solid);
    a styled side with no width is `medium`, 3px (it used to draw
    nothing); a block's border with no colour is its text colour (it
    used to be black). Inline boxes already used the text colour.
  - The front end (`qdfe.c` qdfe_DisplayTable) draws each side on its
    own when they differ, keeping the diagonal corners; HTML tables
    draw as before.
  - Tests: build and analyzer warning-free; host tests pass;
    `css1/5-box.html` items 8-18 and new items 24 (double top, dashed
    right, red groove bottom, no left) and 25-27 (the defaults) checked in the emulator; HTML
    table, colour/background and index pages unchanged.
- CSS Stage 2: dotted and dashed borders, background-position,
  justify, and display:inline on more block tags.
  - Dotted and dashed borders are drawn as dots and dashes, not solid
    (`qdfe.c` dash_border): dots as long as the border is wide (round
    above 2px), dashes three times, ends anchored at the corners.
  - `background-position` works on block backgrounds: `lo_Backdrop`
    keeps the position (`lo_ele.h` pos_x, pos_y, pos_pct), read with
    the cell's CSS background (`laytable.c` lo_parse_bg_position);
    `laydisp.c` lo_display_backdrop tiles from it, both ways, and limits
    repeat-x and repeat-y to the row or column at it.
  - Justified text no longer pushes the first word of a line in: the
    extra space went after every element on the line, not only words
    (`layout.c`, the justify loop and lo_calc_push_right_for_justify).
  - `display:inline` now also works on H1-H6, ADDRESS, BLOCKQUOTE and
    CENTER (`laytags.c` lo_can_be_inline_block); headings stay bold and
    sized and ADDRESS italic (lo_inline_block_font).
  - Tests: build and analyzer warning-free; host tests pass; new items
    `css1/5-box.html` 28-29, `css1/6-layout.html` 11b and
    `css1/3-color-bg.html` 13b, plus 4-text item 12 and 3-color-bg
    items 11-14, checked in the emulator; selectors and index pages
    unchanged.
- CSS Stage 2: inline boxes (spans) give each border side its own
  style and colour.
  - `LO_TextAttr` box_style and box_color are now one per side (top,
    right, bottom, left; `lo_ele.h`), copied and compared per side
    (`layutil.c`). `laytags.c` lo_inline_box_sides fills them: the
    side's own key, else the all-sides one, else solid in the text
    colour. A side with no style already has no width
    (lo_resolve_side_widths), so the all-or-nothing `none` check went.
  - `qdfe.c` draw_side_borders draws sides that differ one at a time;
    tables and inline boxes both use it.
  - Tests: build and analyzer warning-free; host tests pass; new
    `css1/5-box.html` item 30 checked in the emulator; items 16, 19,
    23, 24, 27 and the layout and text pages unchanged.
- CSS Stage 2: inheritance checked against CSS1 with a new page,
  `css1/8-inherit.html` (colour, fonts, text properties, white-space,
  lists, boxes, tables). Colour, fonts, text-align, spacing,
  white-space, list styles and underline already passed; fixed:
  - `text-transform` only looked at the innermost element; it now
    takes the nearest open element that sets it (`laytext.c`
    lo_transform_style_text), once per text run instead of per word,
    and no longer leaks the value it reads.
  - `text-indent` now carries into child blocks without their own
    (`laytags.c`, read up the style stack).
  - Table cells and captions start with the font and colour around
    the table, as in standards mode, not the page default
    (`laysub.c` lo_inherit_parent_font); the inline box, background,
    vertical-align and link look aren't carried over.
  - `</p>` and the end of a top-level list added a blank line even
    with `margin-bottom` set, because the element's style is popped
    before they close: it's now read before the pop (`laytags.c`
    lo_LayoutTag, lo_top_style_has). A top-level list with its own
    `margin-top` no longer adds a blank line above either
    (`LO_ListStruct` own_margin, kept for relayout). Plain HTML
    paragraphs and lists keep their spacing.
  - Tests: build and analyzer warning-free; host tests pass; the new
    page, 4-text, 5-box, 6-layout, selectors, index and html4audit
    checked in the emulator.
- CSS Stage 2: `list-style-image` and `list-style-position`.
  - Both are inherited, so markers look up the innermost open element
    that sets them (`laytext.c` lo_list_style_inherited);
    `lo_PlaceListMarker` places the image or the bullet/number for LI
    and `display: list-item`.
  - Image markers are images with no border or spacing, formatted with
    the style stack hidden so the item's own width or float doesn't
    apply to them (`layimage.c` lo_PlaceMarkerImage). An outside one
    hangs left of the text like a bullet (inside if there's no room).
    If the image fails, CSS says the list-style-type is used: the
    image takes no room and isn't drawn, and the bullet or number
    (kept on the image, `marker_type`/`marker_value`) goes in its place.
  - `inside`: bullets, numbers and images sit at the start of the
    text, which wraps back under them.
  - `list-style-type: none` drew a disc (`qdfe_DisplayBullet` painted
    any unknown type); it now draws nothing.
  - Tests: build and analyzer warning-free, check.sh passes;
    `css1/6-layout.html` items 14-16e checked in the emulator (new
    16b-16e: inherited image, wrapping inside, numbered inside, missing
    image as disc and as numbers); 8-inherit and html4audit unchanged.
- CSS Stage 2: `:first-line` and `:first-letter`; CSS1 is now complete.
  - libstyle keeps the rules (it dropped them before): a selector notes
    its pseudo-element, and `CSS1_CascadePseudo` cascades one for the
    top element, keeping only the properties CSS allows (first-line:
    font, colour, background, spacing, decoration, transform,
    vertical-align, line-height, clear; first-letter adds float,
    margins, padding, borders). Host tests in `csscases.txt` (`@pseudo`).
  - Layout (`laytags.c` lo_pe_*): a block's start tag looks them up;
    they wait in the top state for its first text, and a block inside
    with none of its own passes them on (`div:first-line` styles the
    first `p`'s line). An image or other content before the text
    cancels first-letter; a table, HR or BR cancels both.
  - First-line: its font goes on top of the font stack (marked
    `LO_FIRST_LINE_FONT`) and stays on top as tags open and close
    (`lo_PopFont` remakes it over what's left). `lo_FlushLineList`
    ends it (`lo_EndFirstLine`): fonts opened since are remade without
    it (`lo_InheritFontChange`), so `<em>` across the line break
    keeps its italic and loses the first-line colour. The line's text
    goes through the old per-word layout, which can change font
    mid-run.
  - First-letter: leading punctuation, the letter and following
    punctuation go in a SPAN named `::first-letter`, which
    `LO_PushTagOnStyleStack` gives the pseudo-element's style
    (`CSS1_CopyStyle`); so `float: left` makes a drop cap.
  - Limits: `line-height` and `text-transform` on `:first-line` aren't
    applied; on a window resize the first line's words keep their font
    even if they now wrap differently.
  - Fixed on the way: a box drawn as a table (a float, or a block with
    a border or background) applied its font properties twice, so a
    relative `font-size` compounded (300% came out 9x). The cell now
    just inherits the font set on the outside (`laytags.c`
    lo_SetStyleSheetBoxProperties). `1-selectors` item 4 is now all
    green as well.
  - Tests: build and analyzer warning-free, check.sh passes; new
    `css1/9-pseudo.html` (bold and italic across the first line, drop
    cap, nested div, punctuation, PRE, both together, plain floated
    span) and `1-selectors` items 12-13 checked in the emulator;
    5-box, 6-layout, 8-inherit and html4audit unchanged.
- **CSS 2.1 selectors: `>` and attribute selectors** (`css1.c`).
  - `>` with or without spaces; matching backtracks only past a `>`
    (`a > b c` tries each `b` ancestor), so plain descendant chains
    still take the nearest match.
  - `[a]`, `=`, `~=`, `|=`, and CSS3's `^=`, `$=`, `*=`, with the `i`
    and `s` flags; values must be an identifier or a string (so
    `[y=1]` is invalid, as in CSS). Each adds to specificity b. Values
    of HTML 4's case-insensitive attributes (`type`, `align`, `lang`,
    ...) compare ignoring case unless `s` is given. Namespaces
    (`[ns|a]`) make the rule invalid; sibling combinators stay invalid.
  - Only attributes some selector names are fetched: `CSS1_Sheets`
    collects them (`CSS1_SheetAttrNames`), `LO_PushTagOnStyleStack`
    fetches them with the new `PA_FetchRequestedNameValuesBare` (a
    bare attribute gets "") and the tag stack keeps them
    (`TagStruct.attrs`, a new PushTag argument).
  - Fixed on the way: `PA_FetchRequestedNameValues` leaked the earlier
    value of a repeated attribute and took the last; now the first
    wins, as HTML says.
  - Tests: build and analyzer warning-free, check.sh passes (new child
    and attribute cases, csshost `+` takes `[name=value]`), csshost
    clean under ASan/UBSan; `css1/10-css21.html` checked in the
    emulator (item 3 is red because of the LI bug below);
    1-selectors and 8-inherit unchanged.
  - Found: LI, DT and DD are in `lo_IsEmptyTag`, so they're popped off
    the style stack straight after the tag; `li { color: green }` never
    reaches the item's text, and `li > b` can't match.

- LI, DT and DD as style containers (`css1/11-items.html`):
  - `lo_style_empty` (laytags.c) is `lo_IsEmptyTag` minus LI/DT/DD, used
    for the style-stack pops, so an item's style covers its text;
    `lo_IsEmptyTag` itself is unchanged (layers and titles use it).
  - `LO_ImplicitPop` closes items as HTML does: a new LI (or `</li>`)
    closes the open LI and everything inside it, stopping at its list
    or a table; DT/DD likewise within their DL. The end of a list pops
    whatever is still open inside it.
  - Style fonts now pop by depth (`lo_mark_style_font`,
    `lo_PopStyleFont`): an element removes its own font even if an
    unclosed `<b>` etc. was pushed above it, so its colour/italic no
    longer leaks. The unclosed `<b>` carries on, as in HTML5. This
    applies to every styled element, not only list items.
  - `css1/10-css21.html` item 3 (`ul > li > b`) is now right.
- Fixed: text before a DT, DD, CENTER, BLOCKQUOTE or the end of
  `<p align>` was never drawn (its space was kept). The seven
  `lo_SetLineBreakState` calls in laytags.c passed `!in_relayout`, so
  normal layout took the relayout break, which doesn't draw the line;
  they now pass `in_relayout` (and their `breaking`/`break_type`
  arguments are in the right order; both were 0, so no change there).
  Pre-existing since the 1998 import.
  - Tests: build and analyzer warning-free, check.sh passes;
    emulator: 11-items, 10-css21, 8-inherit, 6-layout, 5-box and
    html4audit look right.

- `position: relative` with `top`/`left`/`bottom`/`right`
  (`css1/12-position.html`):
  - libstyle knows `position`, `top`, `left`, `bottom`, `right`
    (lengths, %, `auto`); csscases.txt covers them.
  - `lo_BeginRelative` (laystyle.c) records the element-id range of the
    positioned element in its doc state; the style pop closes it.
    `left` beats `right`, `top` beats `bottom`; `%` top/bottom count as
    `auto` (no containing block height).
  - `lo_ApplyRelative` shifts the line's elements in a range just
    before the line is flushed, so nothing is redrawn and line wraps
    don't matter. Box (border/background) blocks are one-cell tables
    and move with `lo_ShiftCell`. The flow is untouched.
  - Lines are found by their first element's y, so if that element
    moves, an invisible LO_DIV dummy is put in front of it at the
    line's real place.
  - Repaint and hit tests look `rel_reach` (largest open offset) above
    and below the point. A blank line end (linefeed) only counts as a
    hit if no moved content is there, so moved links can be clicked.
  - Fixed in `lo_SetStyleSheetLayerProperties`: the property strings
    leaked on its early returns.
  - Paint on top: each moved element carries a mark in `edit_offset`
    (unused outside the editor; packed dx/dy, 16 bits each), since
    cell reflow renumbers elements and id ranges go stale. Lines,
    refresh and cells draw unmoved elements first, then moved ones;
    while loading, moved elements within `rel_reach` are redrawn over
    each newly flushed line. Hit tests try moved elements first. Pages
    with no offsets (`rel_used` off) skip all of it.
  - Fixed: a relative span inside a box or fixed-width table didn't
    move, because cell reflow re-makes text pieces from their text
    block. Pieces now inherit the block's mark (`lo_LayoutTextBlock`
    and text splits). Found with a guest-side debug log.
  - `lo_NewElement` always clears `edit_offset`; `lo_rl_FitDiv` skips
    anchors instead of asserting.
  - Limits: floats inside a moved element don't move; overlapping moved
    boxes keep document order while loading; `absolute`/`fixed` are
    ignored (no compositor).
  - Tests: build and analyzer warning-free, check.sh passes; emulator:
    12-position items 1-12 right (moved boxes draw on top, span in a
    box moves, moved link opens); 11-items, 10-css21, 5-box, 6-layout,
    html4table and html4audit unchanged.
- `display: inline-block` (block tags, and LI/DT/DD)
  - The box is a one-cell table (like the border/background boxes,
    `use_table_for_box`) that sits on the line. Its width shrinks to
    fit; `width`, padding, borders and margins work; `text-align`
    inside it aligns its contents.
  - While the box builds, `lo_EndTable` fakes a new line (as floats
    do) so the earlier text stays in the line list. At the end,
    `lo_place_inline_block` restores the line, wraps it if the box
    doesn't fit (renumbering the box's elements), shifts the table
    onto the line and adds it as one inline piece.
  - Baseline: the baseline of the last text line in the box; with no
    text, the box's bottom (as in CSS 2.1). A tall box pushes the
    line's earlier text down.
  - When later text bumps the line's baseline, only `y_offset` moves,
    so `lo_settle_inline_blocks` (end of line flush) moves the box's
    cell contents to match. `lo_shift_line_element` no longer shifts
    cells' contents itself.
  - LI with `display: inline-block` or `display: inline` is no longer
    a list item (CSS 2.1): no bullet, no line break, so nav-bar lists
    sit in a row. Plain lists keep their bullets.
  - Limits: `vertical-align` on the box itself is ignored (always on
    the baseline); only the first cell is used for the baseline;
    negative margins count as 0.
  - Fixed: a CSS box (border or background) inside a table cell drew
    a doubled border, because cell reflow passed the outer table's
    border setting to the box (`no_cell_borders`). FIELDSET in a cell
    is fixed too.
  - Tests: build and analyzer warning-free, check.sh passes (new
    section in csscases); emulator: `css1/13-inline-block.html` items
    1-12 and 11b right, link in a box opens; 12-position, 11-items, 10-css21,
    5-box, 6-layout, html4table, html4audit and html4fieldset fine.
- Optimised build (`-O2`) and big-sheet timing
  - The whole Mac build was compiled with no optimisation (`-O0`). It
    now uses `-O2 -fno-strict-aliasing` (the 1998 code type-puns).
  - `-O2` crashed at launch ("illegal instruction"). Cause: NSPR's
    `StackSpace` trap patch (`mdmac.c`) called the original trap through
    asm glue that rewrote the caller's stack frame. That only worked
    with frame pointers. The glue is now a plain tail jump.
  - NSPR's thread switch (setjmp in a macro) moved into two non-inline
    functions in `macthr.c`, and `LMSetStackLowPoint` is a volatile
    store, so the optimiser can't reorder them.
  - `-O2` and the analyzer found about 65 new warnings, all fixed. Real
    bugs among them:
    - NSPR: `PR_ShowStatus` read past the run queues; `prdtoa`'s
      `spec_case` was used uninitialised (netlib's fix).
    - JPEG: `add_huff_table` copied 256 values from shorter tables.
    - JS: `arguments.length` crashed with no function frame;
      `import` with nothing exported returned garbage; a regexp
      ending in an anchor tested an uninitialised flag; a bad
      `escape()` mask printed garbage.
    - Layout: `prefetchURL` and `form_ele` used uninitialised; a layer
      leaked its state when out of memory; the cell column/row scan
      could walk off the element list.
    - Prefs: a bad colour string left the colour uninitialised;
      `GetCharPref` could leave a string unterminated.
    - Mocha: a failed decoder left a half-started runtime; a bad
      modifiers value was ignored.
    - Bookmarks read the frame before checking the context; global
      history didn't check an allocation.
  - IIci (capped, 64 MB), `css1/14-nosheet.html` and `14-bigsheet.html`
    (Bootstrap 3.4.1, 146 KB):

    | | `-O0` | `-O2` |
    |---|---|---|
    | no sheet, first load | 14.3 s | 5.8 s |
    | big sheet, first load | 42.5 s | 22.0 s |
    | big sheet, again | 35.7 s | 13.0 s |
    | parse the sheet | 14.9 s | 7.3 s |
    | add the sheet | 0.22 s | 0.13 s |
    | style matching | 8 ms a tag | 5 ms a tag |

  - Tests: build and analyzer warning-free; check.sh passes; emulator:
    all css1 pages and the HTML 4, form, cookie, JS, table and entity
    pages render as before with no crash.
- **CSS sibling combinators `+` and `~`** (`css1.c`, `stystack.c`).
  - The tag stack only held the open elements, so a selector couldn't
    see an element's earlier siblings. Now, when some sheet uses `+`
    or `~` (`CSS1_SheetSiblings`), a popped tag isn't freed: it goes on
    its parent's list of closed children (or the root's), and
    `STYLESTACK_GetSiblingByIndex` walks that list backwards. Pages
    without them keep the old behaviour and memory use. Pseudo-element
    boxes (`:first-line` and the like) aren't kept.
  - Matching handles all four combinators in one backtracking walk
    (`match_from`): descendant and `~` try every candidate, `>` and `+`
    only the nearest. Empty elements (IMG, BR) count as siblings.
  - Combinators may have spaces around them; two in a row or one at
    the end make the rule invalid. They add nothing to specificity.
  - Limits: a sheet added after elements have closed can't see them;
    `~` costs one check per earlier sibling, so a very long flat list
    with a `~` rule is slower (not measured on the IIci).
  - Fixed on the way: six `-fanalyzer` warnings in `css1prop.c`
    (`get_url`, `get_family`), all false positives the analyzer can't
    rule out; the host analyzer build is warning-free again.
  - Tests: Mac, analyzer and host builds warning-free; check.sh passes
    (new sibling section in csscases); csshost clean under ASan/UBSan;
    emulator: new `css1/15-siblings.html` items 1-14 right.

- **UTF-8 and Latin-1 to Mac Roman.** UTF-8 pages showed each character
  as several Mac Roman ones ("é" as "√©"), a Latin-1 byte as its Mac
  Roman twin (é as È), and anything Mac Roman lacks as `?`. System 7
  can't draw Unicode, so instead of fonts per character (the old plan)
  page text now becomes Mac Roman as it arrives:
  - `lib/libi18n/macroman.c`: UTF-8 decoding as WHATWG says (one `?`
    per bad byte or cut-short sequence; surrogates and overlongs are
    bad); windows-1252 for pages labelled iso-8859-1, us-ascii or
    windows-1252; Mac Roman back to UTF-8 and windows-1252 for forms
    (what windows-1252 lacks is sent as `&#N;`, as browsers do).
    Characters Mac Roman lacks get stand-ins of up to 3 bytes: `EUR`,
    `1/2`, `x`, `->`, `-`, fullwidth to ASCII, Latin letters to the
    nearest Mac Roman letter (ő to o, ầ to â). Invisible ones (combining
    marks, zero-width spaces, soft hyphens, variation selectors, the
    BOM) are dropped; the rest (Cyrillic, CJK, emoji) are `?`. The
    tables came from Python's `mac_roman`/`cp1252` codecs and
    `unicodedata`.
  - The euro: Mac OS 8.5 moved 0xDB from the currency sign to the euro.
    `main()` asks Gestalt and calls `intl_macroman_set_euro()`; before
    8.5 the euro is `EUR`.
  - `fe_ccc.c`: UTF-8 now goes to a Mac Roman window (its entry comes
    before UTF-8 to UTF-8, which decides the window charset), as do
    Latin-1 and ASCII; Mac Roman to Latin-1, ASCII and UTF-8 use the
    new encoders. Form submission already converts window to document
    charset through this table.
  - `ucs2.c`: entities and numeric references (`&rarr;`, `&#8364;`)
    use the same stand-ins; `INTL_UnicodeToStrLen` allows 3 bytes each.
  - Choosing the encoding (`net_junk.c`), when HTTP gives none: the
    first 1024 bytes are held (WHATWG's prescan) and then checked for a
    UTF-8 BOM (`detectu2.c`), a META charset, and valid UTF-8 with some
    non-ASCII (sniffed, as browsers do); else the default. Before, only
    the first network read was looked at, which often ended before the
    META, and the relayout that should have fixed that is a stub: a
    fresh load of a UTF-8 META page was garbled, a cached one right.
    The us-ascii shortcut (bytes passed unconverted) is gone. A UTF-8
    sequence cut short at the end of a page is one `?`.
  - `csnametb.c`: WHATWG's labels `utf8`, `unicode11utf8`,
    `unicode20utf8`, `x-unicode20utf8`, `cp1252`, `x-cp1252`,
    `iso8859-1`, `iso88591`, `csisolatin1`.
  - Tests: new host test `charhost` (102 checks, run by check.sh),
    clean under ASan/UBSan and the analyzer; Mac, analyzer and host
    builds warning-free; check.sh passes. Emulator (Quadra, uncapped):
    new pages `utf8.html` (extended), `utf8bare.html`, `utf8bom.html`,
    `latin1.html`, `ascii.html` right on fresh and cached loads;
    `charform.html` sent `caf%C3%A9+%E2%80%9Cq%E2%80%9D+%E2%80%94+EUR5+%CF%80`
    and `charform1.html` `caf%E9+%93q%94+%97+EUR5+%26%23960%3B`; replayed
    Wikipedia, Macintosh Garden and Slashdot have no mojibake left
    (Wikipedia's Japanese and Russian names are `?`).
- **View > Tidy Page** (December 2026), off by default. Unticked,
  nothing on a page is hidden: without scripts, what a page hides can
  never be revealed. So `display: none` (also TEMPLATE, SVG text and a
  closed DIALOG) and NOEMBED content show. Ticked, those are hidden, as
  are elements that are both `visibility: hidden` and
  `position: absolute` or `fixed` (closed menus, which would otherwise
  sit in the page since there's no absolute positioning), and the page
  reloads. Test page `hidden.html`. Also fixed: a list inside
  `display: none` left the following text indented. In seven live pages
  recorded with netscorch-webtest, hiding by default had lost
  Wikipedia's table of contents and python.org's submenus. Ticked,
  SELECT and TEXTAREA under `display:none` are still not submitted.
- **View > Style Sheets** (December 2026), ticked by default. Unticking
  it sets `browser.enable_style_sheets` off (kept across launches) and
  reloads, so a page the layout can't cope with reads as plain HTML.
  Checked in the emulator on a recorded Slashdot front page.

## Milestone 4: Working without JavaScript

- **The JavaScript engine is gone from the build** (December 2026).
  NetScorch is a no-JavaScript browser (`unimplemented.md`); `js/src`,
  `lib/libmocha` and `modules/libhook` stay in the tree but aren't
  built. The app is 561 KB smaller.
  - `cmd/macfe68k/nojs.c` (was `mochastubs.c`) holds the `LM_`, `ET_`
    and `HK_` entry points, each doing what Netscape did with
    JavaScript off (`ET_SendEvent` runs form closures at once,
    `ET_PostMessageBox` calls `FE_Alert`/`FE_Confirm`).
    `network/main/mknojs.c` replaces PAC (`NET_LoadProxyConfig`
    fails, so loads fall back to the manual proxy) and the JavaScript
    cookie filter. The mozilla event queue, used only by libmocha, is
    gone from `browser.c`.
  - `prefapi.c` reads prefs scripts with its own parser
    (`pref_ReadScript`): calls to the pref functions with strings
    (joined with `+`), 32-bit integers and booleans; `//` and `/* */`
    comments; CR, LF or CRLF line ends; a missing `;` only at a line
    break. Other statements are skipped. It checks a whole file before
    applying any of it. Differences from the engine: the full int32
    range is accepted, and a number with a fraction is ignored (none
    in the shipped scripts).
  - A broken user prefs file is left unchanged and the defaults are
    used, as before; now an alert gives the error line once the first
    window is up (`check_prefs` in `browser.c`). Before, the alert went
    to `FE_Alert` with no window, which shows nothing.
  - Fixed on the way: a prefs file with Mac (CR) line ends lost
    everything after its first `//` comment.
  - Not fixed: with `bDelete`, `ET_ReflectWindow` leaked handler
    blocks with JavaScript off in the old code too; not confirmed at
    runtime.
  - Tests: Mac and host builds warning-free; check.sh passes; a test
    program built against `prefapi.c` with ASan/UBSan matched all 632
    default prefs against a Node.js run of the old scripts, round-tripped
    hostile strings and limits, and rejected bad files with the right
    line; emulator: pages load, `NOSCRIPT` shows, scripts, `onload` and
    `onclick` don't run, prefs (CR line ends too) load and save, and a
    broken file brings the alert.

### Real sites: Wikipedia crashes and memory (Dec 2026)

- How it was tested: the netscorch-webtest repo's workflow loads pages
  live through nethost (ASan/UBSan) on a GitHub runner and records every
  response; `replay.py` serves the recording to the emulator byte for
  byte, with the guest's Hosts file pointing the sites' names at the
  host and a replay CA in Trusted Certificates.
- The Terminator 2 article crashed the Mac on reload (16 MB partition:
  11 MB free, then 7.4 MB by the third load, then out of memory).
  - Memory cache (`mkmemcac.c`): a write that ran out of memory dropped
    the cache copy but only marked it `delete_me`, so it and its
    segments leaked, and a later abort (a reload during the load) used
    the NULL copy and wrote into Mac low memory. Both paths check for
    NULL; copies nobody can read are freed at once;
    `NET_MemCacheConverter` read `mem_seg` after freeing it.
  - Layout (`layout.c`, `laycell.c`): a table cell or caption still open
    at the end of the page was deleted without freeing its saved tags
    or its elements, about 1 MB per load of that article. The outermost
    open cell's tag chain and contents are now freed as normal cells
    are.
  - After both, T2 held steady at about 11.5 to 11.8 MB free over four
    loads.
- `cl_layer.c` line 595 assertion on the second load: a table cell
  reflow moved an inline image whose layer was NULL. Guarded in
  `lo_UpdateElementPosition` (`laytext.c`).
- The `cvchunk.c:182` assertion from the old open-bugs list never came
  back: three live nethost runs and the replays loaded all 158
  responses cleanly. The crash the user saw was the out-of-memory one.

### HTML5 markup and floats (Dec 2026)

- Parser (`pa_mdl.c`): HTML5 and unknown elements lay out as DIV (block
  elements such as `header`, `nav`, `section`, `main`, `figure`) or
  SPAN, keeping their own name for CSS selectors and end tags.
  `template`, `svg` and a closed `dialog` are hidden; `details` shows
  open; media elements show their fallback. `<br/>`, `<hr/>` and
  `<link/>` parse as void tags. End tags match the open element by its
  own name, generically (`laystyle.c`).
  - Found with malloc canaries on the way: the buffer for the rewritten
    tag was `len + 32`, too small for the hidden-style text, a heap
    overflow on `<dialog>`. Now sized from the strings it holds.
- A 404 or 500 answer for a stylesheet no longer replaces the page
  (`mkhttp.c` keeps the preset content type for error statuses).
- Floats: a float's margins now keep text away from it (`laytable.c`
  adds them to the margin stack); closing a block with margins no
  longer drops the floats beside the line, which drew the next text on
  top of the float (`laystyle.c`); a float's bottom margin isn't added
  below the line; a float's CSS width no longer narrows the text
  column, which put right floats on the left (`laytags.c`).
- Tests: `html5.html`, `floats.html`; T2 and the pages that crashed
  during the hunt load zoomed without crashing in the emulator.

### Boxes inside cells and inline-blocks (Dec 2026)

- Google's search field didn't show, so there was nowhere to type. Its
  buttons sit in bordered `display:block` spans inside inline-blocks,
  in a centred table cell. A box (a block with a border or background,
  drawn as a one-cell table) with no CSS width was given a fixed width
  of the whole line, even while its cell or inline-block was still
  being measured; that forced the cell past the window's right edge,
  and the centred field was drawn off screen.
- `laytags.c`: in a cell's measuring pass (the cell has no width yet,
  `allow_percent_width` FALSE), the box's width is the same share of
  the cell as a percentage, which that pass ignores, so the box
  shrinks to fit; the relayout at the cell's real width resolves it,
  so the box fills the cell as before.
- `layrelay.c`: the relayout resized nested tables with percentages
  always allowed (`lo_SetTableDimensions(..., TRUE, TRUE)`); it now
  uses the state's own flags, as the first layout does, so an
  inline-block's boxes don't take the whole outer cell.
- Tests: `boxcell.html` (boxes in 100% and auto cells, in an
  inline-block, at top level, long text in an auto cell) and
  `gform.html`; real Google now shows its field and buttons side by
  side; Wikipedia, RetroGameTalk and the table, fieldset, background
  and HTML5 test pages are unchanged.

### XHTML, XML and Markdown files (Dec 2026)

XHTML is read as HTML, as every browser does with pages served as
`text/html`; nothing parses it as XML. `testpages/xhtml.html` (and the
same file as `xhtml.xhtml`) showed the HTML5 parser already coped with
the XML declaration, the XHTML doctype, `xmlns` and `xml:lang`, `<br />`
and other void tags, `<![CDATA[ ]]>` and `<?php ?>` in the body (both
become comments, per the HTML spec), `<span/>` (the slash is ignored,
so the span stays open) and the commented CDATA idiom in styles and
scripts. Three things were missing:

- `&apos;` showed as text; it's in the entity table now (`pa_amp.c`).
- A page served as `application/xhtml+xml` brought up the Save dialog.
  That type now has the same converters as `text/html` (`browser.c`),
  and `.xhtml` and `.xht` files get it too (`mktypes.h`).
- `.xml` and Markdown files were saved rather than shown. `text/xml`,
  `application/xml`, `text/markdown` and `text/x-markdown` now show as
  plain text (`browser.c`); `.md` and `.markdown` files are
  `text/markdown`. Test files: `testpages/note.xml`, `testpages/readme.md`.

### Empty elements in real XHTML (Dec 2026)

Under HTML rules `<script src="x.js"/>` opens a script that swallows the
rest of the page, and `<div/>` or `<span/>` leaks its style onward; XML
reads them as whole empty elements. For a page served as
`application/xhtml+xml` (and only those), the parser now follows such a
tag with its end tag (`pa_close_empty` in `pa_parse.c`) and doesn't
enter script, style, title or textarea text mode for it. HTML's void
elements (`br`, `img`, `input`...) are left alone, since an end tag
would make a second one. The charset converter (`net_junk.c`) records
the type in `URL_s->xhtml` before renaming it for the parser; the cache
keeps the real type, so a page from the cache behaves the same.

Test: `testpages/xhtml3.xhtml` shows every line in plain text;
`xhtml3.html`, the same file as `text/html`, shows the HTML behaviour
(everything after the empty script in the head turns into script text).

### Jumping to an id (Dec 2026)

Checking the XHTML 1.0 compatibility guidelines (Appendix C, with
`testpages/xhtml2.html`) showed that `#name` in a URL only found
`<A NAME>`. HTML 4 and 5 make any element's `id` a target, and modern
sites (Wikipedia's section links, for one) only use ids.
`lo_SetIdAnchor` (`laytags.c`), called from `lo_LayoutTag` for every
start tag, adds the id to the same name list `<A NAME>` uses, marked
`pending`; `lo_BindPendingIds` (`layutil.c`) points it at the next
element laid out, so the jump lands on the element's first line. It
also does the `<A NAME>` check for a page loaded with a #fragment.

A fragment that matches nothing used to scroll to the end of the page
(the 1998 code); it now stays at the top, as the HTML spec says
(`layout.c`, the end-of-document branch).

Test: `testpages/ids.html` jumps to an h2 id, a div in a table cell, an
`<A NAME>`, a span holding an `<A NAME>`, an `<A>` with both, a missing
one, and `xhtml2.html#target` on another page, both by loading the URL
and by clicking. The rest of `xhtml2.html` already worked: full boolean
attributes (`checked="checked"`, `selected="selected"`,
`noshade="noshade"`, `nowrap="nowrap"`), `<br></br>` and line breaks
in attribute values.

### Missing intermediate certificates (Dec 2026)

- Bug: https://macintoshgarden.org/ failed with "isn't from an authority
  NetScorch trusts" (BearSSL error 62). Its server sends only its own
  certificate, without the Sectigo "Public Server Authentication CA DV
  R36" intermediate that signed it; `openssl s_client` fails the same
  way. Chrome fetches the missing certificate and Firefox ships the
  known intermediates; servers set up like this are common.
- Fix: `network/ssl/intermediates.pem` holds 66 issuing CAs of the big
  public CAs (Let's Encrypt, Google Trust Services, Sectigo, ZeroSSL,
  DigiCert, GoDaddy, Starfield, Amazon, GlobalSign, SSL.com), taken
  from Mozilla's CCADB report of non-revoked, unexpired intermediates
  with the Websites bit, one per subject and key. `mkroots.sh` adds
  them to `tlsroots.c` after the roots as trust anchors, each only if
  `openssl verify` chains it to a root in the bundle and it is valid
  now, its extended key usage (if any) allows TLS servers, and it has
  no name constraints (BearSSL doesn't check an anchor's own
  extensions). The netlib code is unchanged. 21 KB more in the app.
- `tlsroots.c` was regenerated from curl.se's bundle (SHA-256
  e356a521…, Mozilla data of 3 Dec); its 113 roots are byte for byte
  the ones from the 9 Dec mirror bundle before.
- The chain came from a new step in the netscorch-webtest workflow
  that saves `openssl s_client -showcerts` for each HTTPS page in
  `out/certs/`.
- Tests: a BearSSL check of macintoshgarden.org's own certificate alone
  gave error 62 with the old `tlsroots.c` and 0 with the new one, and
  still 56 (wrong name) for another host name; rootcheck passes for all
  179 anchors; check.sh passes; the Mac build is warning-free.
- Also found: emaculation.com, emulation.gametechwiki.com and
  phoronix.com answer GitHub's runners with Cloudflare's "Just a
  moment..." JavaScript check (403), so they can't be recorded from
  there; not a NetScorch bug.

### PNG images (Dec 2026)

- libpng 1.6.59 is in `modules/libpng` (read side only; `VENDOR.txt`
  says where it came from and how `pnglibconf.h` was made from
  `ns68k.dfa`). One local change in `pngrutil.c`, for a warning-free
  build. It uses the zlib already in `modules/zlib`. About 28 KiB of
  68k code.
- `modules/libimg/src/ipng.c` feeds libpng's progressive reader
  (`png_process_data`) and hands rows to `il_emit_row` as `gif.c` and
  `jpeg.c` do. Everything comes out as 8-bit RGB or RGBA; interlaced
  images are kept whole and drawn pass by pass. As Chrome and Firefox
  do, it ignores bad zlib checksums, and an image that goes bad after
  some rows keeps those rows. The `il_png_*` stubs left `fe68k.c`;
  `browser.c` registers `image/png`, and `bundle.r` has a `PNGf` FREF so
  PNG files can be dropped on the app.
- Alpha: `if.c` makes a mask for an image with alpha as it does for a
  transparent GIF. `scale.c` had three bugs, all on paths no 1998 decoder
  used: the alpha strip ran over the display width rather than the
  source width, so a scaled-up PNG overran its row buffer (found as a
  heap corruption hang in the emulator), the mask test read the wrong
  bytes, and an image with alpha and no mask (a backdrop) wasn't blended.
  The strip is now `il_strip_alpha`, which blends onto the background
  colour when there is no mask.
- Tests: `pnghost` (see `test.md`) over the 175 PngSuite images and
  libpng's 23 crashers, in 1-, 7- and 4096-byte pieces and whole;
  `claude/tools/pngref.c` (the system libpng) agrees on every image but
  the damaged ones, where we keep the rows decoded. In the emulator:
  `png.html` (natural, scaled, interlaced, in a table, every PngSuite
  copy) and `pngbg.html` (a PNG backdrop), and Wikipedia's logo.

### Opening an image on its own (Dec 2026)

- Bug: opening any image URL (GIF, JPEG or PNG) showed "Assertion
  failure: dobj == ic->stream->data_object" and then a blank page.
  `IL_ViewStream` writes a small page with an `<IMG>` and connects the
  stream to that image's container, assuming the old page is thrown away
  as soon as "<HTML>" is written. Since the charset converter holds text
  until the end, it was thrown away later, freeing the container the
  stream was writing to.
- Fix: `IL_ViewStream` (`external.c`) now writes and completes the page
  first and only then connects the image (one buffer, without the stray
  NUL byte it used to send, and the view stream is freed). A container
  marked `is_view` is kept while its stream is live and released by
  `il_release_view_container` when the stream ends (`ilclient.c`,
  `if.c`).
- Tests: `test.gif`, `test.jpg`, `png/alpha.png`, `png/interlace.png`
  and a 2000x1500 PNG opened directly, each twice (the second from the
  cache), with the right window title.

### Broken and large GIFs (Dec 2026)

- Bug: replaying retrogametalk.com gave "Assertion failure: ic->clients
  == NULL" (`ilclient.c`), and with OK a second one in the image cache.
  An animated GIF there (600x608, 57 frames) failed to decode: its
  encoder uses a "deferred clear", going on with 12-bit codes after the
  4096-entry table is full, which `do_lzw` treated as an error. On an
  error `il_gif_write` then set `IC_ABORT_PENDING`, which means "the
  page has let go of this image"; but the page still held it, so
  `il_netgeturldone` freed the container while the page and the image
  cache still pointed at it.
- Fixes in `gif.c`:
  - `do_lzw` stops adding to the table when it is full instead of
    failing.
  - Errors leave `ic->state` alone; netlib calls `il_abort`, which
    marks the image bad and tells the page.
  - A second frame with a bigger local colormap freed the old one while
    the colour space still pointed at it, so a file ending there freed
    it twice. Found with the new harness and ASan.
  - A comment block was copied one byte past what had been read; it
    also wrote through the buffer when memory ran out. Running out of
    memory while gathering data went on with a NULL buffer.
  - An unknown decoder state looped for ever; it is now an error.
  - `q` is never NULL now; a separate flag says whether data has been
    gathered, which the analyzer can follow.
- Tests: `gifhost` (see `test.md`) over the GIFs made by
  `hosttest/gif/mkgifs.py`; every frame of the retrogametalk GIF and of
  `anim.gif` matches ImageMagick's. In the emulator: retrogametalk and
  its GIF on their own, and `testpages/badgif.html`.

### Analyzer warnings (Dec 2026)

- The host analyzer build found warnings in code it hadn't built
  before: `NOT_NULL` in a DEBUG build is now an inline function the
  analyzer can see (`xp_mcom.h`; `xp_str.c` keeps the extern one), an
  unset result in `XP_HashListAddObject`, `get_url` in `css1prop.c`
  rewritten without its strdup, and an unchecked allocation in
  `layjava.c` that the Mac analyzer then found.

### Refresh: meta refresh and the Refresh header (Dec 2026)

- Bug: duckduckgo.com showed a blank page. Its no-script fallback is
  `<noscript><meta http-equiv="refresh" content="0; url=&quot;...html&quot;">`
  with `body { display: none }`, and NetScorch never refreshed:
  `FE_SetRefreshURLTimer` was the `stubctxt.c` no-op. Seen in the
  emulator with `refresh.html`.
- Parsing (`NET_ParseRefresh`, `mkutils.c`) follows HTML's shared
  declarative refresh steps: a time (fraction dropped, capped at 18
  hours), then `;`, `,` or a space, an optional `url=` in any case, and
  the URL whole, so `;` and `,` stay in it, up to a closing quote.
  Something other than a time, or a `javascript:` URL, gives nothing.
  The old parser split on `;`, which broke URLs like Yahoo's.
- The first refresh a document gives wins. HTTP parsing keeps the
  header's in the URL struct (cleared before each request, so a
  redirect's doesn't stick). Layout copies it into the top state, and
  a META's goes there directly (`lo_MetaRefresh`, `laytags.c`). That
  also works after netlib has finished, which is when a META comes
  after a style sheet: before, it was dropped with `nurl`.
- `lo_FinishLayout` hands the refresh to the front end once the page
  has loaded (the load event). netlib's own call in `mkgeturl.c` is
  gone; it also came for images and style sheets.
- `browser.c`: `FE_SetRefreshURLTimer` sets a timer per window. Any
  new load, Stop or closing the window cancels it, and the Stop button
  is lit while it waits. A refresh to the page itself reloads it.
  Once the new page shows, the refreshing page's history entry is
  removed (as navigating with "replace" does), so Back skips it.
- Tests: Mac, analyzer and ASan/UBSan builds warning-free. nethost has
  11 Refresh-header cases (`/refresh?VALUE` in modsrv). In the
  emulator: `refresh.html` reaches `refresh2.html` and Back goes to the
  page before it; `refresh3.html` (META after a style sheet, 3 s) and
  `refresh5.html` (15 s, Stop cancels it) also work.


### Netlib traces with `%` in them (Dec 2026)

- `net_Trace` (`mktrace.c`) passed each formatted trace to `PR_LOG` as
  the format, so a URL holding `%n` or `%s` was formatted again: with
  `NETHOST_LOG` set, nethost aborted on
  `http://.../refresh?0;url=x%25n...`. It's now logged with `"%s"`, and
  skipped while `NETLIB` is still NULL (before `NET_InitNetLib`) instead
  of reading its level through a NULL pointer. `_MK_TraceMsg` gained its
  missing `va_end`. The Mac's log level is off, so it never printed
  these.

### Form controls with display:none (Dec 2026)

- DuckDuckGo's no-JS bot challenge could not be answered. Each picture
  is a LABEL for a checkbox with `display:none`, and layout skipped an
  INPUT under hidden content, so the label had no control and nothing
  was submitted. Seen in the emulator with a copy of the page.
- As in current browsers, an INPUT with `display:none` (its own or an
  ancestor's) is now made and kept in its form, not laid out, and
  marked `LO_ELE_HIDDEN` (`lo_ProcessInputTag`, `layform.c`). It is
  submitted and reset, and a LABEL acts on it (checkbox and radio
  toggle, submit and reset act; text fields can't take the focus). The
  Mac front end never draws one (`qdfe_DisplayFormElement`), radio
  arrow keys skip it, and Tab never reaches it (tab stops come from the
  laid-out lines). A hidden image input is still left out: only a click
  on it submits. SELECT and TEXTAREA under `display:none` are still
  dropped.
- Tests: Mac, analyzer and ASan/UBSan builds warning-free; host tests
  pass. In the emulator, `hiddenctl.html` gives the expected queries
  after label clicks and after Reset, Tab skips the hidden controls, and
  `ddgchallenge.html` submits the picked pictures.

### Pictures sized by CSS after a linked sheet (Dec 2026)

- On DuckDuckGo's bot challenge each picture showed full size instead of
  in its 100x100 box. Any `<link rel=stylesheet>`, even an empty one,
  did it: while layout waits for the sheet, `lo_BlockedImageLayout`
  starts each IMG early and sized it then, when its containing DIV
  wasn't laid out yet, so `width:100%` resolved against the whole
  window. The replay (`lo_PartialFormatImage`) kept that size, and the
  image was also requested from the decoder at it.
- The size code (attributes, then CSS) is now one function,
  `lo_ImageSizeParams` (`layimage.c`), used by both paths. The replay
  sizes the image again in its real box; if the size changed it drops
  the early image and lays the tag out normally (the data is cached).
- Tests: Mac, analyzer and ASan/UBSan builds warning-free; host tests
  pass. In the emulator, `linkimg.html` and a copy of DuckDuckGo's
  challenge with its two linked sheets show 100x100 pictures.

### Linked style sheets on Reload (Dec 2026)

- A linked sheet was dropped when the server answered 304 Not Modified
  (Reload, or a page revisited), so the page showed unstyled: seen in
  the emulator with `linkimg.html` and a copy of DuckDuckGo's challenge.
  netlib sends the revalidated cache copy with `server_status` 304, and
  `lo_css_exit` (`laycss.c`) took only 0 and 2xx. It takes 304 too.
- Tests: Mac, analyzer and ASan/UBSan builds warning-free; host tests
  pass. In the emulator `linkimg.html` stays styled on Reload.

### CSS keyword sizes on images (Dec 2026)

- Wikipedia's poster drew as a thin line: its rule gives the IMG
  `height:auto`. A keyword (`auto`, `inherit`...) parses as 0 with the
  keyword as its units, and `lo_get_width_or_height_from_style_sheet`
  (`laystyle.c`) then clamped 0 to 1 pixel. A keyword now sets no CSS
  size, so the HTML or natural size stands (`inherit` is no longer
  read as inches).
- The old "Wikipedia JPEGs don't load" bug no longer reproduces: in a
  new recording every request got 200, and the pictures (now from
  `thumb.wikimedia.org`, added to the guest Hosts file) show.
- Tests: Mac, analyzer and ASan/UBSan builds warning-free; host tests
  pass. In the emulator `autosize.html`, `linkimg.html` and the
  Wikipedia Terminator 2 replay show full-size pictures.

### CSS width and height on form controls (Dec 2026)

- Controls took their size only from SIZE, COLS and ROWS: Google's
  search field (`width:496px`) was drawn at `size=57`.
- Layout (`lo_form_css_size`, `layform.c`) reads the control's own CSS
  width and height when its element is made: text and password fields,
  submit/reset/button inputs, SELECT and TEXTAREA. They are the whole
  drawn box (no `box-sizing`; controls draw no CSS padding). Pixel sizes
  are kept, a percentage width is resolved against the line when the
  control is placed (`lo_form_apply_css_size`; skipped in a table cell's
  measuring pass), and keywords such as `auto` change nothing
  (`LO_SSNumberIsKeyword`, now shared with images).
- A single-line control keeps its text centred in a taller box: its
  baseline moves down by half the extra height, in layout and in the
  front end alike (`form_rect`, `field_inner`, `draw_field`), so the
  text, TextEdit and caret line up.
- `lo_SetStyleSheetBoxProperties` no longer narrows the line's margins
  to an INPUT, SELECT or TEXTAREA's width (as for images): a 50% field
  came out at 25%, and text after a sized field would wrap.
- `<BUTTON>` elements too: the element is made at `</BUTTON>`, when its
  style is gone, so `lo_BeginButtonTag` reads the size into the top
  state (`lo_form_read_css_size`) and `lo_EndButtonTag` gives it to the
  element; BUTTON is also kept out of the margin narrowing.
- Tests: Mac, analyzer and ASan/UBSan builds warning-free; host tests
  pass. In the emulator `formsize.html` (typing in the tall and 50%
  fields; a click low in the tall Go button submits; the 150x40 BUTTON
  submits `i=b`), `gform.html`,
  `ddgchallenge.html` and `hiddenctl.html`.

### Cookies by today's rules (Dec 2026)

All in `mkaccess.c`, `net_IntSetCookieString` unless said.
- Domain (RFC 6265 5.3): a leading dot is optional, so
  `domain=example.com` is kept (the 1997 two-dot test refused it). The
  page's host must be the domain or below it on a label boundary, and not
  an IP address. A public suffix is refused (`net_CookieIsPublicSuffix`:
  no dot, or a common second level under a two-letter country, like
  `co.uk`; there's no Public Suffix List), unless it is the host itself,
  when the cookie is for that host alone. Domain cookies are stored with
  a leading dot, and `NET_GetCookie` matches with
  `net_CookieDomainWithin`, so `example.com` gets its own domain cookies.
- `Max-Age` is read and beats `Expires`, capped at 400 days. An expiry
  already past (`Max-Age=0` or less, or an old `Expires`) deletes the
  stored cookie, as sites log out; `NET_SetCookieStringFromHttp` had
  dropped such a cookie before it got there.
- Limits: 180 per host and 1000 in all (were 20 and 300). Each costs
  about 250 bytes and every change rewrites the whole cookie file, so
  the total is below Firefox's 3000. Updating a cookie no longer pushes
  out another.
- A cookie whose name and value pass 4096 bytes is refused, not cut
  short; a path or domain over 1024 bytes is ignored.
- Tests: Mac build warning-free; host tests pass, with new cases at the
  end of `cases.txt` (through the test proxy, so any host name works):
  domain sharing and refusals, host-only public suffix, IP hosts,
  Max-Age and Expires deletion, the 4096-byte limit, 25 cookies on one
  host. Bodies checked by hand with `nethost -o`.

### Corrupted large PNGs: a GCC bug (Dec 2026)

`claude/testimages/big4k.png` showed vertical lines, then garbage, from
source row 442. zlib's `inflate_fast`, built by GCC 16.1 at `-O2`, had
`moveb %a4@+,%a0@(0,%a4:l)`: the CPU uses the bumped `a4` in the
destination, so bytes landed one place late. The same compiled zlib failed
identically under `qemu-m68k`, so the emulator was not at fault. The whole
build now uses `-fno-auto-inc-dec` (about 6 KB bigger), which also removes
the same pattern from NSPR's `lshift`. Toolchain libraries (newlib,
libgcc) are prebuilt without the flag and weren't audited.

### Interlaced PNGs opened on their own (Dec 2026)

An interlaced PNG is assembled over its seven passes, so `ipng.c` kept a
buffer of the whole image: 46 MiB for a 4000x3000 one with alpha, which
failed to a broken-image icon when opened on its own. Now the buffer keeps
only the pixels `il_emit_row` will use at the size shown: the last source
row of each output row (the others are dropped by `il_emit_row` anyway)
and the columns `il_scale_RGB_row` and `il_alpha_mask` pick, by the same
Bresenham steps. Each row is expanded into the row buffer, combined with
the pass, and the kept columns saved back. Shown at full size, nothing
changes. A 4000x3000 image now needs 3 MiB.

Tested: `pnghost -s WxH` scales like `scale.c`, and `check.sh` runs the
pngsuite `basi*` files and their `basn*` twins at 13x9 and 50x40 and
fails if they differ (it does with the column copy deliberately broken).
On the host the interlaced and plain 4000x3000 images give the same CRC
at full size and at 1024x768, peaking at 11 MB instead of 93. In the
emulator the interlaced one opened on its own now shows (about 16 s)
instead of a broken-image icon.

### Bookmarks menu (Dec 2026)

Add Bookmark (⌘D), which becomes Remove Bookmark on a bookmarked page,
then the bookmarks by title. `cmd/macfe68k/bookmarks.c` keeps them in
":NetScorch Bookmarks" beside the prefs, in the bookmarks.html format
with Mac Roman titles; it edits only the one line, so folders and other
content in the file stay, and saves through a temporary file. Netscape's
`bkmks.c` isn't used: it expects its own bookmarks window. Limit 200.

Tested: `markshost` (also under ASan/UBSan); in the emulator, add, open,
remove and restart, and no memory growth over 20 add/remove rounds.

### `javascript:` links do nothing (Dec 2026)

They showed "This Location (URL) is not recognized". `load()` in
`browser.c` now drops such addresses (links, forms, typed). Checked in
the emulator.

### Frame links (Dec 2026)

Frameset pages were blank. `lo_frame_link` in `laytags.c` now puts a
link in place of each `FRAME` and `IFRAME`, and `FRAMESET` is otherwise
ignored, so `NOFRAMES` content shows. Frames 1 pixel or smaller, empty,
`about:` and `javascript:` ones get no link. Tested in the emulator on a
saved copy of spacejam.com/1996; no leak across reloads (`heapsnap.py`).

### gophers:// (Dec 2026)

Gopher over TLS, port 70 by default, in `mkgopher.c`, using the same TLS
layer and certificate warnings as HTTPS. There is no formal standard.
Menu links to the same host and port stay `gophers://`; links elsewhere
are plain `gopher://`, since a menu can't say whether a server does TLS.
No gopher proxy is used, and pages are disk-cached only if HTTPS ones
are. Tested in the host harness and the emulator; no leak across
reloads.

### Legacy charsets (Dec 2026)

windows-1250/1251/1253/1254/1257, ISO 8859-2/4/5/7/9, KOI8 and CP866
pages were converted to Mac charsets whose fonts an English System 7
lacks. They now go to Mac Roman like UTF-8 (`macroman.c`, tables in
`sbtables.h` from `claude/tools/sbtables.py`), and Greek and Cyrillic are
spelt in Latin letters, in UTF-8 pages too. Forms are sent back in the
page's charset, but Greek or Cyrillic text that came with the page
(hidden fields, default values) is sent as the Latin spelling. Tested in
`charhost` and the emulator.

Left as is: a Russian, Greek or Central European System 7 gets the same
spellings, not its own letters, and a META charset past the first 1024
bytes is ignored (the standard puts it within them).

### Delete All Cookies (Dec 2026)

A button on Preferences > Cookies. It acts at once, like the Clear Cache
buttons. `NET_DeleteAllCookies` also removes `MagicCookie`, since
`NET_SaveCookies` doesn't write an empty list and the cookies would come
back. Tested in the emulator: the file stays gone after a relaunch.

### About box credits (Dec 2026)

The About box has its own alert (132) with the name, credits, short licence
notices and the memory line. The fixed text is in browser.r, one item per
notice, since `^0` holds at most 255 characters. Checked in the emulator.

### Search menu (Dec 2026)

Search > DuckDuckGo/Bing/Yahoo empties the Location field; Return sends
the words (UTF-8, form-escaped) to that engine, once. Esc, leaving the
field or an empty Return cancels. The table is `engines[]` in browser.c.
Checked in the emulator up to the host lookup (the URLs, including `&`,
`+` and é); the real sites were not reached from there.
Kagi (a few free searches without an account; the user found the plain
page works with JavaScript off), Lycos, FrogFind and Wiby were added
later, not tried from the emulator.

### Save Page (Dec 2026)

File > Save Page (Command-S) saves the current http(s) page's HTML through
download.c, from the cache when it is there (`FO_CACHE_AND_SAVE_AS`, which
needed its cache converter registered). A form's answer that has left the
cache is not fetched again. Pictures are not saved. Checked in the
emulator: a plain page, a gzip page (saved decompressed and reopened), a
POST answer (not re-sent) and Cancel. The "no longer in the cache" alert
was not exercised.

### Save Image (Dec 2026)

Holding the mouse on an http(s) or file picture for half a second pops up
"Save Image...", which saves it through download.c like Save Page
(`image_hold` in browser.c, `qdfe_image_at` in qdfe.c). Releasing without
moving chooses nothing, and a quick click on a linked picture still follows
the link. Background pictures are not covered. Checked in the emulator:
saved JPEG, GIF and PNG files matched the originals, plus release without
choosing and a linked picture (hold and click). Saved PNGs are PNGf with
QuickTime PictureViewer's creator ('ogle'; JPEGView cannot read PNG), set by
the image/png entry in macprefsNav.js.

### Open File (Dec 2026)

File > Open File (Command-O) shows the system Open dialog (all files) and
loads the choice as a file:// URL, the same path as a dropped document.
`qdfe_choose_file` in qdfe.c is shared with form "Browse..." buttons.
Checked in the emulator: an HTML page, a JPEG, Cancel and Browse.

### Find on page (Dec 2026)

Edit > Find (Command-F) and Find Again (Command-G) use `LO_FindText` and
`LO_SelectText`, case-insensitive, wrapping to the top. `draw_text` in qdfe.c
fills the background of selected text. There is no compositor here, so
`lo_HighlightSelect` and `lo_RefreshElement` now skip layer calls without one
(they asserted in cl_comp.c). Checked in the emulator: off-screen and table
matches, Find Again with wrap, not found, click to clear.

### Control Guide (Dec 2026)

Help > Control Guide lists keyboard and mouse controls in two columns, drawn
by `draw_guide` in browser.c (DLOG 134). Add new controls to `guide_keys` or
`guide_mouse` there, and to the Read Me. Checked in the emulator.

### Factory bookmarks (Dec 2026)

The user's nine sites are in `header` in bookmarks.c, the starting file
when "NetScorch Bookmarks" is missing. An existing file is left alone.
markshost checks that removed ones stay removed.

### Hotline browsing (Dec 2026)

`hotline://host[:port]/folder/` logs in as a guest and shows the folder
(`network/protocol/hotline/mkhotline.c`), one connection per page. Mobius
takes one connection per address every 2 seconds and drops the rest before
the greeting, so those are retried. Names are MacRoman. No "agreed" is
sent for the server's agreement. Tested with `claude/tools/hotlinesrv.py`
(host tests), a real Mobius server and the emulator.

TLS (Dec 2026): `hotline://host:5600/` (Mobius's TLS port; the port is what
says TLS) is the same over TLS, with transfers on 5601. A TLS server on
another port isn't recognised. A certificate failure shows the same page as
`https://` and `gophers://` (`NET_TLSShowErrorPage`, `tlspage.c`). Tested as
above, including a certificate for another name, loaded anyway.

Trackers: `hotline://host:5498/` (the port is what says tracker) shows the
tracker's list as links, up to 2000; other ports and tracker passwords aren't
supported. Six are factory bookmarks, so only a Mac with no bookmarks file yet
gets them. The host only routes 127.0.0.1, so the fake tracker answers in turn
with its variants. No public tracker's name resolved from the test host, so
real ones are untried.

Logins (Dec 2026): `hotline://name@host/` asks for the password, and so does
a refused login, a guest's included (three prompts a load). A login that
works is remembered until quit (the last four), so each page doesn't ask
again; a server refusing guests gets it unasked. Links carry the name, never
the password. `NET_ParseURL` drops the name, so it's read from the address,
as FTP does.

Downloads: a `hotline://` address without a final `/` is a file, fetched
over port+1 while the login connection stays open. The server's type,
creator, resource fork and Finder flags (label, custom icon, stationery,
bundle) are kept when saved. Pictures and text show in the window instead;
`TEXT` counts as text only for a name with no extension. Mobius doesn't
refuse a folder or a missing name: a folder arrives typed `fldr` (listed
instead), and a missing file stops after its headers.

Huge backgrounds (Dec 2026): a 2200×1457 progressive JPEG background on
hotline.retro-os.live ran the 16 MB partition out on reload (broken banner,
missing table, an assertion in `cvchunk.c`). JPEG and PNG backgrounds over
`IL_BACKDROP_MAX_PIXELS` are now unpacked smaller (1/2, 1/4...); in-page
pictures and GIFs are unchanged. A progressive JPEG whose coefficients won't
fit is skipped. Also fixed: the assertion (now no crash or alert on a bad
chunk), an HTTP error from the data read with the headers being ignored, and a
one-byte over-read in `PL_strnchr`/`PL_strnrchr`.

## Sideways scrolling in one-line fields

Text fields and the Location field now scroll to keep the caret in view.
TextEdit only scrolls within `destRect`, so `qdfe_te_home` makes a one-line
field's much wider than its view. Emulator-verified: typing past the edge,
arrowing back, Undo and the Location field. Textareas are unchanged.

## Editing in password fields

Password fields now edit like text fields: caret, clicks, arrows, selection
and scrolling. Their TextEdit record holds only bullets, so the password is
never in it; `secret_edit` makes each change to both. Copy and Cut stay off.
Emulator-verified by submitting: mid-string typing and Backspace, paste over
a selection, Undo/Redo and MAXLENGTH. Mouse drag-select is untested.

## Preferences: always use my fonts

Appearance has "Always use my fonts, not the page's"
(`browser.use_document_fonts` 0). Emulator-verified: applies on OK, survives a
restart, and unticking brings the page's fonts back.

## The Referer header, and its switch

Links, forms and pictures send a Referer following the web's default,
`strict-origin-when-cross-origin` (`net_referer_for` in `mkhttp.c`): the full
page address within its own site, only the site's to others, nothing from
https to http. Typed addresses and bookmarks send none. The Cookies panel has
"Don't tell sites which page I came from" (`network.sendRefererHeader`).
Emulator-verified against two local sites; the https case was not run.

## The "Identify as" drop-down

The Navigator panel chooses the User-Agent: NetScorch (default), Firefox,
Mobile phone or Text browser (`general.useragent.choice`). Emulator-verified
with Mobile phone: the header changes on OK and survives a restart. Firefox and
Text browser were not selected, and no real site has been tried.

## GIF decoder crashes

Found by mutation fuzzing under ASan/UBSan. A crafted GIF could hang the
decoder (unknown NETSCAPE2.0 sub-block) or corrupt memory (negative buffer
size, first LZW code past the roots, 12-bit root codes, clearing a frame right
of the screen). Short extension blocks and pixel values past the colormap read
out of bounds. The NETSCAPE2.0 "buffering" sub-block is now ignored. All have
a GIF in `claude/hosttest/gif/`; the set was loaded on the emulator.

## Failed allocations in tables and line clipping

Found with `-Wnull-dereference`. A table whose subdocument or row/column span
record can't be allocated is now dropped, and `clipline.c` stops or skips on a
failed copy. Forced table failures on the emulator didn't crash; the line
clipping paths were not run. The other warnings had no route found to them
from running out of memory. `-Wuseless-cast` and `-Wformat=2` showed no bugs
in the places checked (casts were sampled, not all read).

## HTML parser crashes

Found the same way (`claude/hosttest/parsehost.c`): a NUL byte in an attribute
value overflowed the heap; a high-bit byte in a tag name indexed before the
lowercase table; and every unterminated comment or quote nested
`PA_MDLComplete` once more, which would overflow the Mac's stack. It loops
now. Cases are in `claude/hosttest/parse/`.


## CSS 1 float placement

The eight placement rules of CSS 1 section 4.1.4 were each tried on a page in
the emulator. A float too wide for the room beside earlier ones goes below
them, floats nested in blocks, cells and other floats keep the block's
margins, and a floated block after text stays on that line if it fits
(`claude/testpages/floattext.html`). `text-align` and `ALIGN` on a float now
apply inside it. Resizing the window gives the same page as loading it at that
size. `<table align=left>` after text follows the same rule. Floated lists
don't yet: see `plan.md`.

Images, and `<input type=image>`, lay out and draw their own CSS box
(`lo_set_image_box`, `lo_ApplyImageBox`). Before, the margins and border went
to an empty box beside the image. A floated image after text stays on the line
if it fits. With CSS `float`, the gap to the text is the CSS margin, so none
unless the page asks; `ALIGN=left/right` keeps Netscape's 3 pixels. The page
is `claude/testpages/imgbox.html`.

## CSS 1 paint order and floats (December 2026)

- Every box's background and border is drawn before floats, and floats before
  text (`lo_paint_phase`), so a block pulled up by a negative margin no longer
  hides the text above. While a page loads, overlapping lines are drawn again
  (`lo_RedrawPulledUp`). 5.5.01, 5.5.03, 5.5.05.
- An auto-width block beside a float draws its background and border on under
  the float (`bleed_left`, `bleed_right`). 5.5.25c. The box itself is still
  narrowed, so its text doesn't widen again below the float.
- After a float at the start of a line, word widths are measured from the
  float's edge, so it no longer inflates a table cell's minimum width. 4.1.1.

## CSS 1 test suite fixes (December 2026)

Eric Meyer's suite (127 pages) was run in the emulator, with every test
repeated inside a table cell. The first run passed 45 of 106 test pages; the
bugs were fixed and all 106 rerun.

- Cells, coloured or bordered boxes and floats lay out twice, and the second
  pass lost most CSS. Each style change is now an element both passes carry out.
- Also fixed: list margins, backgrounds and floats; `:first-letter`; cell and
  image borders; `nowrap`; `HTML`'s background and selector; percentage widths,
  `auto` margins and margin collapsing; `PRE` in cells; a crash at the end of a
  list on a page with no style sheet.
- After the rerun: `capitalize` across inline elements and after brackets;
  inherited percentage and number `line-height`; `TABLE` width; negative
  `margin-left` in cells; percentage `HR` width; list padding;
  `vertical-align: middle` on images.
- The disk cache no longer reuses a file name after a restart (temp names come
  from `TickCount`), which could show another page's cached copy.
- Not bugs: 5.5.25d's black lines (the suite's `blank.gif` is missing);
  5.5.26's "tall" float (two 50px images, stacked); 5.5.26b's table beside the
  floats and its `H1` size. 5.6.1 shows `display: none` text because Tidy Page
  is off, by choice.
- Large sheets are slow on the IIci (Bootstrap 3's 146 KB takes 7.3 s to
  parse); left as is.
- The user's CSS 1 notes were retested with layout reports: nothing lost a
  break after a wrapped line (4,824 cases), `medium` measured the same
  everywhere, and a coloured block ends right under its last line's letters,
  about 1px above Chrome's, which CSS1 allows.
- The box acid test (Acid1, 5.5.26c: `test5526c.htm` with `sec5526c.gif`;
  user uploads, not in the repo) passes: boxes match the reference to within
  a pixel; lines wrap a little differently, as the fonts do.

## HTML test suite comparison (December 2026)

Text was compared with Chrome on the W3C HTML 4.01 test suite, the HTML
3.2/4/5 sample pages and probe pages. All HTML 4.01 elements and named
characters are recognised, and no fault particular to 3.2 showed. Only what
is drawn was checked, not clicking or form submission. Tests whose pictures
and frame pages are on w3.org were not judged (not in the user's copy of the
suite). What is left out by choice is in `unimplemented.md`.

## XHTML-Print test suite (24 December 2026)

The 111 pages of the W3C suite (`xhtml-print/current/tests`, the user's
copy, not in the repo) were drawn in the emulator, served both as
`text/html` and as `application/xhtml+xml`, and compared with Chrome by
`claude/tools/xhtmlcheck.py`. None crashed; all also parse cleanly in
`parsehost` under ASan/UBSan.

- Served as XHTML, 73 pages match Chrome word for word and 37 differ.
  `xhtml_conform-BF-06` isn't compared: Chrome, reading it as HTML, loses
  everything after its `<textarea ... />`.
- Differences looked at and expected: drop-down lists' options, list
  numbers and `<object>` pictures are counted differently; `NOSCRIPT` and
  `<script src>` contents show; broken pictures show their ALT text, cut
  off if the box is too small (`xhtml_conform-BF-10`); invisible
  characters such as `&zwnj;` print as typed, which the suite allows.
- One departure, left by choice (see `unimplemented.md`):
  `<object type="unknown/unknown">` naming a JPEG shows the picture instead
  of its fallback text (`3_10-BF-04`).
- Only the words and pictures drawn were compared, not fonts, colours,
  table spans or form controls' values.

## Sideways scrolling of pages (24 December 2026)

A page wider than the window gets a bottom scroll bar (`hbar` in
`browser.c`), shown only then, above the status strip. Scrolling moves the
port's origin, as vertical scrolling does, so drawing, clicks, pop-ups and
form fields follow without changes. Left and right arrows scroll; Find and
Tab bring their target into view sideways too. The bar is hidden before a
new page is laid out, so layout always gets the whole height.

Tried in the emulator (Quadra setting): bar, arrow keys, typing in a field,
pop-up menu, link and Find far to the right, a narrow page, Back and
shrinking the window. Reload and Back return to the left edge.

## Save All Text (December 2026)

File > Save All Text writes the page's words to a TEXT file.
`qdfe_page_text` walks layout's lists itself, floating cells last. Netscape's
`LO_SelectAll`/`LO_GetSelectionText` (`laysel.c`) were tried first and
dropped: nothing had ever called them, they asserted on a finished page
(`end_last_line` is NULL by then), left out floats, and found their way out
of table cells by screen position. Test page: `testpages/savetext.html`.

