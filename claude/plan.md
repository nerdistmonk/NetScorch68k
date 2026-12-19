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
- Memory: a 12 MB partition (16 MB preferred). System 7.6 with Open
  Transport takes about 5.5 MB, so that means 20 MB of RAM (24 MB for
  the preferred size); on 16 MB only 10.7 MB is free and NetScorch
  won't open. Our IIci setting has 64 MB.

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

**The original June 1998 source drop is no longer used.** The 1998 code
in the repo stays, but anything missing from it (FTP, Gopher, the PNG
glue, character-set tables) is written new, from the specs and current
libraries, not brought back from the drop. Don't ask for it.

The 1998 behaviour is a baseline, not a limit: the goal is a modern
browser, so departing from it is fine when the change is a real
improvement (say so in `completed.md`). Be sure to check any 1998 era
code for bugs before implementing it because the reference codebase from
1998 is very buggy.

## Milestones

Each milestone ends with its exit test passing in the emulator.

**Where we are:** milestone 1; what is left is listed under it below.
Setting up a fresh machine is in `claude/test.md`; the AppleBridge test
loop is under Testing below. Notes on finished work are in
`claude/completed.md`.

### 0. Foundation (done)

The engine builds and runs on System 7, with HTTP, a scrolling page
window, text, tables, forms, images and Netscape's alerts. Details in
`claude/completed.md`.

### 1. A browser you can use on plain HTTP

Finished work is in `claude/completed.md`. Not planned: HTTP pipelining
(optional in the RFC, broken in practice), HTTP/2 and HTTP/3.

Left:

- Preferences follow-up: the Proxies panel has no SSL proxy field
  (add it with HTTPS in milestone 2).
- **Full HTML 4.01** (the user's requirement): every element and
  attribute in the W3C HTML 4.01 spec (Strict, Transitional and
  Frameset), all 252 named character entities and hex references,
  rendered as the spec describes. Required before milestone 2: the
  user wants the rendering right before adding security on top. Work
  from the local spec copy
  (`/root/work/html/html4/html4-specs/www.w3.org`) and the test pages
  in `/root/work/html/html` (`html401.html`, `html401-2.html`,
  `html32.html`). Done so far is in `completed.md`. Left, both in
  milestone 3: characters Mac Roman lacks (`&euro;`, `&alpha;`,
  `&rarr;`) show as `?` until the character-set work, and `IFRAME`
  shows its fallback content until frames exist. ACCESSKEY is left
  out on purpose; see `unimplemented.md`. CSS is separate (milestone
  3, "CSS").

Open issues found along the way:

- The insecure (HTTPS) image icon has not been seen yet (the delayed
  icon has).
- The download disk-full alert has never been seen: no test fills the
  disk.

**Exit test:** browse the local test pages and the plain-HTTP retro sites
(see Testing) for an hour on the IIci setting with no crash.
Passed: the user ran it for an hour, reloading constantly, with no crash;
the one memory leak it showed has been fixed.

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
refused; real HTTPS sites on the test list load. Cookies marked `secure`
are sent over HTTPS only.

### 3. The modern web, readably

- UTF-8 and Latin-1 pages convert to Mac Roman, with sensible fallbacks
  for characters Mac Roman lacks. Almost every site today is UTF-8.
  Today (`entity.html`, `utf8.html`): a Latin-1 byte shows as its Mac
  Roman twin (é as È), UTF-8 shows as several Mac Roman characters each,
  and characters Mac Roman lacks (€) show as `?`. Entities and decimal
  references (decimal and hex) already convert.
  But when a page is known to be UTF-8 before it is parsed (an HTTP
  `charset=utf-8`, or any reload of a page with a UTF-8 META), the
  window charset is UTF-8: entities, numeric references and `Q`'s quote
  marks are converted to UTF-8 bytes and drawn as Mac Roman (`&eacute;`
  as `√©`). On a first load with a META, the window is still Mac Roman
  when they convert, so they look right. Seen in the guest with a
  UTF-8 META page loaded twice.
  For Latin-1 the 1998 path is in place but `FE_GetSingleByteTable`
  (`fe68k.c`) returns NULL: there are no conversion tables. The plan
  below replaces that path; any tables it needs are made from the
  Unicode Consortium's mapping files.
  Plan: keep page text in UTF-8 until it is drawn (window charset UTF-8
  for every page) and have the front end pick a font per character:
  Times or Courier for what Mac Roman has, Symbol for Greek, arrows and
  maths, `?` only when no font has it. The parser can't do this today: it
  turns entities into Mac Roman bytes as it reads them, so the missing
  characters are lost before drawing. This also fixes the UTF-8 entity
  bug above. Everything that handles page text needs the change:
  measuring and line breaking, form fields, titles, the status bar and
  link text. On System 7 neither Mac Roman nor Symbol has `€` (Mac OS
  8.5 added it at Mac Roman 0xDB and Symbol 0xA0), so show `EUR` there.
- Cookies, so logins work. Netlib already stores, saves and sends them,
  accepting all with no prompt (the 1998 default), but it follows the 1997
  rules, and today's sites send cookies it gets wrong (all in
  `mkaccess.c`, `net_IntSetCookieString`):
  - `domain=example.com`, today's usual form, is refused: the domain must
    contain two dots, so only `.example.com` passes. Follow RFC 6265
    instead (a leading dot is optional), but still refuse a bare
    top-level domain like `com` or `co.uk`.
  - `Max-Age` is ignored, so a cookie that has only `Max-Age` ends with
    the session, and `Max-Age=0` doesn't delete one.
  - Limits: 20 cookies per server and 300 in all; when full, the oldest
    is dropped. Sites today set more than 20 per domain, so a login
    cookie can be pushed out. Raise the limits after measuring memory use
    (Firefox allows 180 per host).
  - A cookie over 4 KB is cut short and stored broken; refuse it instead.
  - Attributes are found with a substring search, so `secure` anywhere
    after the first `;`, even inside another attribute's value, marks
    the cookie secure. Parse the attributes properly.
- PNG images (then add a `PNGf` FREF to `bundle.r` so they can be
  dropped, like GIF and JPEG). Today they are stubbed: `if.c` recognises PNGs and hands
  them to `il_png_*` stubs in `fe68k.c`, so each shows the broken-image
  icon. Build a current libpng and write new glue (`ipng.c`) that
  feeds it through libpng's progressive reader (`png_process_data`) and
  hands rows to libimg as `gif.c` and `jpeg.c` do. Use the current zlib
  already in `modules/zlib` (vendored for gzip pages; only the inflate
  side is there). Check the code
  size and decode speed on the IIci, and that alpha is drawn the way
  transparent GIFs are (`if.c` and `scale.c` have code for PNG alpha).
- WebP images, after PNG, if worth it. HTTP Archive's 2024 Web Almanac
  (Media chapter) puts WebP at 12% of image requests (JPEG 32.4%, PNG
  28.4%, GIF 16.8%, SVG 6.4%, AVIF about 1%), but its crawler is Chrome,
  which asks for WebP; many sites send it only when asked, so a browser
  that doesn't would see less. Don't add `image/webp` to `Accept`, so
  sites keep sending JPEG or PNG where they can, and only decode the WebP
  that comes anyway. It would be a new `iwebp.c` on the pattern of
  the PNG glue, over libwebp's incremental decoder (`WebPIDecoder`). Use a
  current libwebp (CVE-2023-4863, a heap overflow exploited in browsers,
  was in its lossless decoder). Measure first: lossy WebP is VP8 and
  likely decodes two to three times slower than JPEG on the IIci, and the
  decoder adds perhaps 150-250 KB of code. SVG (a vector renderer) is a
  much bigger job and isn't planned.
- Form gaps: sideways scrolling in text fields, full editing in password
  fields, Tab between fields, `FILE` uploads, list
  drag-select, greyed-out disabled controls.
- Frames (`FRAMESET`) and `IFRAME`: the front end has no child
  windows yet (`FE_MakeGridWindow` is a stub), so IFRAME shows its
  fallback content.
- Bookmarks menu.
- `gophers://` once HTTPS is in.
- Native CSS1 (see "CSS" below).

**Exit test:** log in to a site on the test list and read UTF-8 articles
with correct punctuation.

#### CSS

**Today no CSS applies at all.** Netscape 4 turned each style sheet into
JavaScript Style Sheets source (`csstojs.c`), ran it in mocha to fill
`document.tags`/`classes`/`ids`, and looked those up per element
(`jss_GetStyleForTopTag`, `libstyle.c`). With JavaScript off,
`lo_ProcessStyleAttribute` and the `<STYLE>` end tag (`layscrip.c`) drop
the sheet at `LM_CanDoJS`, and external sheets are converted in the
mocha thread (`et_mocha.c`). Seen in the guest: seven CSS1 test pages
(selectors, fonts, colour and background, text, box, layout, units)
draw as plain HTML, `style="color:green"` included.

**Goal:** CSS1 (W3C Recommendation, 2008 errata) done properly and
without JavaScript. Where CSS1 is vague, follow CSS 2.2, which defines
the same features precisely. JSSS (`<STYLE type="text/javascript">`,
`document.tags`) is dropped, as KEYGEN was: no site uses it.

**Keep the layout interface.** Layout reads styles only through the
style stack (`STYLESTACK_PushTag`/`GetStyleByIndex`, `stystack.c`) and
the per-element `StyleStruct` (`STYLESTRUCT_GetString`/`GetNumber`,
`stystruc.c`), keyed by the JSSS names in `laystyle.h` (`fontSize`,
`marginLeft`). Each element's struct holds only its own declared
values; layout does inheritance through its own font and margin stacks.
A struct keeps a declaration if its priority is at least the old one's,
so applying matching rules in source order with priority =
importance + specificity gives the CSS cascade. The native code fills
the same structs, so `laytags.c` needs no change to start with.

**Stage 1: parser and cascade** (new `lib/libstyle/css1*.c`, replacing
`csstojs.c`, the generated `csslex.c`/`csstab.c` with no sources,
`jssrules.c` and the JSSS half of `libstyle.c`):
- Tokenizer and parser following CSS 2.2 section 4 (core syntax and
  error recovery; CSS1 section 7.1 is the same rule): unknown
  properties, bad values and unknown at-rules are skipped, comments,
  escapes and `<!--`/`-->` handled.
- Selectors: type, `.class`, `#id`, descendant, `:link`/`:visited`/
  `:active`, `:first-line`/`:first-letter`, grouping. A selector with
  anything else (`>`, `[attr]`, `*`) is dropped whole, as CSS 2.2
  requires, until a later stage adds it.
- Declarations: `!important`; shorthands (`font`, `margin`, `padding`,
  `border*`, `background`, `list-style`) expanded at parse time into
  the longhand names layout reads; values checked against each
  property's CSS1 grammar and stored as layout expects (strings, or
  `SS_Number` with units).
- `@import` (before any rule) and `@media` (apply `all` and `screen`,
  skip the rest). `@media` is CSS2, but modern sites put much of their
  CSS in it.
- Rules indexed by the rightmost simple selector (id, class, tag), so
  an element only tests the rules that could match it. Descendant
  parts are matched against the tag stack. Class lists
  (`class="a b"`) are matched word by word.
- Cascade: user-agent (layout's built-in HTML rendering), then author
  sheets in document order, then `!important`. The `style` attribute
  is parsed as a declaration list straight into the element's struct
  at ID-beating priority, replacing today's hack of renaming the
  attribute, cloning the tag and blocking layout on a script.
- `<STYLE>` (`type` absent or `text/css`, `media` honoured) is parsed
  when its end tag arrives, with no layout block. `<LINK
  rel=stylesheet>` and `@import` are fetched through netlib into a
  small collecting stream; layout blocks until they arrive (as now),
  then parses them. A failed fetch unblocks without a sheet. Each
  sheet's URLs resolve against the sheet's own URL.
- The `browser.enable_style_sheets` pref still turns CSS off.

Host tests: the parser and cascade build into the host harness with a
fake tag stack, so tokenizing, error recovery, shorthands, specificity
and matching are tested there under ASan/UBSan. The guest is only for
drawing.

**Stage 2: layout gaps**, found with the CSS1 test pages (to be kept in
`claude/tests/css1/`, one page per area, green = pass). Ordered by how
much real pages need them: `display:none`; colour, fonts and text
properties; margins and padding on blocks; `background-color` and
`background-image` on blocks (today faked by wrapping the block in a
table, `use_table_for_box`); borders; `width`/`height`; `float` on any
element (today only images and tables) and `clear` on blocks (`<div
style="clear:left">` sits beside the float); list styles;
`white-space`; `:first-line`/`:first-letter`; `background-position`
and `background-attachment` (`fixed` may draw as `scroll`, which CSS1
allows). Each property's inheritance is checked against the spec,
since layout's stacks may pop some too early.

**Later, case by case:** cheap, common CSS 2.1 parts once CSS1 is done
(`*`, `>`, attribute selectors, `display:inline-block`, `position:
relative`). Not planned: flexbox, grid, transitions, web fonts.

**Measure on the IIci:** parse time and memory for a large modern sheet
(100 KB or more, mostly rules that match nothing). If it's too slow,
skip rules whose selectors can't match HTML 4 elements at parse time,
or cap sheet size.

### 4. JavaScript

- Start the JavaScript runtime (mocha) and turn `javascript.enabled` on.
- Scripts that fail must not crash or hang the browser; limit run time.
- `document.cookie`. Netlib ignores `HttpOnly` today, so scripts would see
  those cookies too; hide them from scripts.
- Controls outside a FORM sit in an implicit form (`implicit` in
  `lo_FormData`) that isn't reflected, so scripts can't reach them yet.
  Reflect them as form-less elements, and keep implicit forms out of
  `document.forms` (`LO_EnumerateForms` and friends count every
  `lo_FormData` today).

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
    3. Boot with `DISPLAY=:99 basilisk68k --config prefs-ab-fast` (no CPU
       limit; `prefs-ab` or `prefs-iici-ab` only for timings). Poll
       `LISTDIR:untitled:` until it answers (about 2 s after boot), then
       send `LAUNCH:untitled:NetScorch`.
    4. Drive it from Python with `claude/tools/ab.py`: `open_url(url)`
       loads a URL (a Get URL Apple Event) and returns at "Document:
       Done"; `goto(url)` types it into the address field instead.
       Also `reload()`, `click(x, y)`, `shot(png)` and
       `readfile("untitled:<file>")`. Use `runpages.py` for a batch of
       pages. A page is checked once per session, so an edited test page
       needs `reload()`. The other tools are listed in `claude/test.md`.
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

- **The memory budget.** Set at a 12 MB partition (16 MB preferred). The
  About box shows free heap now and the lowest since launch; the HTML 3.2
  spec needed about 5.3 MB. Re-check against real sites once the site test
  list exists.
- **The site test list.** Deferred until milestone 2 (HTTPS) is done.
- **Cookie controls.** There's no way to see, delete or refuse cookies.
  Netlib has "refuse third-party" and "never accept" settings, but no
  window to set them. The 1998 per-site allow and block lists and the
  cookie viewer (`CookieManagement`) aren't built. Decide whether 1.0
  needs any of these.

## How to work on it

- Our code is in `cmd/macfe68k`. Fix Netscape's code in place, keeping the
  change small.
- Confirm a bug in the emulator before fixing it (`claude/test.md`).
- Keep tests short: host harness first, the uncapped Quadra next, the
  speed-limited settings only for timings the user asked for (see "Keep
  tests short" in `claude/test.md`).
- Check `claude/completed.md` first: the problem may have been met before.
- When an item is done, move its notes to `completed.md` and leave a line
  for it in the milestone's Done list here.
- Every build must be warning-free under `-Wall -Wextra`, the 1998 code
  included; fix a warning when it appears, never call it "known".
- Commit only when asked.
