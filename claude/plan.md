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
- Memory: a 12 MB partition (16 MB preferred), so 16 MB of RAM.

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

The 1998 behaviour is a baseline, not a limit: the goal is a modern
browser, so departing from it is fine when the change is a real
improvement (say so in `completed.md`).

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

Done (notes on each in `claude/completed.md`): the `m1.html` checks
(page colour, animated GIFs, images in tables, form submit); the platform
layer (file calls, history and cache file names, the allocator); the
status line and Stop; the toolbar and address field; the resizable window;
Back and Forward with a Go menu; prefs, and the -192 launch failure;
refused connections; the disk cache and global history dates; images
(broken-image icons and placeholders, `BACKGROUND` images); CPU sharing
(alerts, launch and the first page load); Apple Events, the Finder bundle and
document icon, `file:` URLs and folder listings; table backgrounds
between cells; Return submits forms; table memory leaks; the memory
partition (12 MB minimum, 16 MB preferred).

Left:

- The home page is hardcoded to the test server (`HOME_URL`,
  `http://10.0.2.2:8000/`, in `browser.c`), so the release opens on a
  refused-connection error away from the emulator. Kept on purpose while
  releases are only for torture testing (user's call); make it a pref
  once the preferences GUI exists.
- A redirect to `https://` is fetched over plain HTTP, with `https://`
  still shown in the address field. Until milestone 2, refuse it with a
  clear message instead.
- Error dialogs say "Mozilla" (e.g. "Mozilla is unable to locate the
  server"); they should say NetScorch.
- From the user's torture testing:
  - There's no way to open a second window, so only one page can be
    open at a time. Add File > New Window (Cmd-N). Next up. The engine
    already handles several contexts; the work is moving the front end's
    per-page globals (`browser.c`, `qdfe.c`) into a per-window structure.
    Netscape's own front end (`cmd/macfe`, C++ PowerPlant, not ported)
    shows what the engine expects when a context is made and freed.
    Tabs could build on this later.
  - F5 should reload the page.
  - The up and down arrow keys should scroll the page a few lines per
    press, like modern browsers, when the address field isn't being
    edited.
- **Full HTTP/1.1** (RFC 9110 semantics, RFC 9111 caching, RFC 9112
  messages), required by the user before milestone 2. Done: `Host`,
  kept-open connections, chunked bodies, 100 Continue, conditional
  requests (304), ranges, 301, 302 and 307. Missing, each to be shown
  failing against `modsrv` first:
  - 303 (GET after a POST, used by logins) and 308 (keep the method;
    common for permanent moves) are unknown to `mkhttp.c`.
  - Other 1xx responses (e.g. 103 Early Hints, which carries headers)
    must be skipped like 100; today only 100 is.
  - Content codings: `gzip` and `deflate` through `cvunzip.c` on a
    current zlib (see milestone 3; it moves here), then `gzip, deflate`
    back in `Accept-Encoding`.
  - Chunked trailers (headers after the last chunk) are read and
    dropped safely.
  - Caching: `Vary` (store or reuse a response only for the same request
    headers), `no-cache` forcing revalidation, `s-maxage`/`private`
    ignored correctly, `Age` counted in freshness. `max-age`,
    `no-store` and `must-revalidate` are parsed (`mkutils.c`); check
    they are honoured.
  - A response with both `Transfer-Encoding` and `Content-Length` uses
    the former; conflicting `Content-Length`s are an error; 204, 304 and
    HEAD responses have no body even if headers suggest one.
  - `Connection: close` and a server closing a kept-open connection
    mid-reuse retry idempotent requests once.
  - 401 with `WWW-Authenticate: Digest` (only Basic today, check), 407
    for proxies, 429 and 503 `Retry-After` shown sensibly, 416.
  - `Content-Disposition` filename (RFC 6266, including `filename*`) for
    downloads.
  - Not planned: pipelining (optional in the RFC, broken in practice),
    HTTP/2 and HTTP/3.
- **Full HTML 4.01** (the user's requirement): every element and
  attribute in the W3C HTML 4.01 spec (Strict, Transitional and
  Frameset), all 252 named character entities and hex references,
  rendered as the spec describes. Required before milestone 2: the
  user wants the rendering right before adding security on top. Work
  from the local spec copy
  (`/root/work/html/html4/html4-specs/www.w3.org`) and the test pages
  in `/root/work/html/html` (`html401.html`, `html401-2.html`,
  `html32.html`); first run them in the guest and list what fails.
  Netscape 4's known gaps: `IFRAME`, `BUTTON`, `LABEL`,
  `FIELDSET`/`LEGEND`, `OPTGROUP`, `COL`/`COLGROUP`, table `RULES`/
  `FRAME`, `Q`, `ABBR`/`ACRONYM` titles, `INS`/`DEL`, most entities;
  frames are untested in this front end. CSS is separate (Netscape 4's
  CSS1 is partial).

Fixed after the user tested the prototype release (real-network bugs the
local Python server hid):

- Chunked pages showed chunk sizes (`2bc`) and could hang; gzip pages
  showed binary. See milestone 3, "HTTP details".
- A name that doesn't exist (NXDOMAIN, e.g. frogfind.net) stopped on
  "Assertion failure: 0, at nsprpub/pr/src/md/mac/macsockotpt.c:188"
  before the "unable to locate" dialog. Open Transport reports it as
  `kOTBadNameErr`, which `macsock_map_error` didn't list. It now maps it
  to `PR_DIRECTORY_LOOKUP_ERROR`, the other likely OT errors to their
  NSPR errors, and anything else to `PR_UNKNOWN_ERROR` without asserting.

Open issues found along the way:

- Heap corruption under `many.html` (2,000 images, each a new URL), on
  the Quadra. After several hundred requests, the HTTP request built by
  `net_build_http_request` (`mkhttp.c`) is already wrong before it
  reaches the socket. The first bytes of its buffer are overwritten
  (e.g. `\r\n\xd4\xf0\0\0\0\x32...`), so the server gets requests
  starting at "Accept:" and answers 400. The browser then stalls and
  starves the guest; Cmd-. and Cmd-Q get it back after 10–20 minutes.
  - The buffer is a 322-byte `NewPtr` block, freed after every send, so
    each request reuses the same address. Once corruption starts, every
    later request at that address is hit: something keeps writing
    through a stale pointer to memory it no longer owns. It is not an
    overflow of the request itself (the damage starts at byte 0).
  - Seen with python `http.server` (headers and body in separate
    segments) more than with a server that sends them in one, so the
    response-reading path (line buffers) is a suspect.
  - Next step: trace `NewPtr`/`DisposePtr` with callers to find the
    block's earlier owner. One such traced run died after 46 requests
    without writing its trace.
  - Rare in normal browsing so far, but it could crash anywhere.
  - Not seen since 57e91ca (16 MB partition): five `many.html` runs on
    the Quadra, each with 2,000 fresh URLs (10,000 requests), gave no
    400, stall or crash. A rerun on the old 8 MB partition didn't bring
    it back either (1,870 requests, no 400) before memory ran out, so it
    looks fixed by earlier work rather than hidden. Watch for it during
    the exit test. (Below 12 MB the browser starves on this page; that
    is below spec and not a bug.)
- Leaving `many.html` trips `client_deleted` at
  `modules/libimg/src/ilclient.c` line 1350 (not rechecked since the
  socket fix).
- Delayed (images off) and insecure (HTTPS) image icons not yet seen.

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
refused; real HTTPS sites on the test list load. Cookies marked `secure`
are sent over HTTPS only.

### 3. The modern web, readably

- UTF-8 and Latin-1 pages convert to Mac Roman, with sensible fallbacks
  for characters Mac Roman lacks. Almost every site today is UTF-8.
  Today (`entity.html`, `utf8.html`): a Latin-1 byte shows as its Mac
  Roman twin (é as È), UTF-8 shows as several Mac Roman characters each,
  `&#x..;` hex references aren't understood (HTML 4, after 1998), and
  characters Mac Roman lacks (€) show as `?`. Entities and decimal
  references already convert.
- HTTP details today's servers expect: `Host` header, a sensible
  `User-Agent`, redirects. Done early, as they blocked milestone 1
  testing: chunked transfer (the 1998 decoder in `cvchunk.c` was never
  registered, so chunk sizes like `2bc` showed in pages; it also spun
  forever when a CR and its LF arrived in separate reads), and
  `Accept-Encoding: identity` in place of `gzip`, which no decoder could
  undo (frogfind showed binary). Test with a server that keeps
  connections open and sends chunked, gzip-if-asked pages; Python's
  `http.server` answers HTTP/1.0-style and hid both bugs.
- gzip pages: moved to milestone 1 ("Full HTTP/1.1"). Notes kept here:
  `Content-Encoding: gzip` pages download smaller over
  slow links. The 1998 decoder `network/cnvts/cvunzip.c` is in the drop
  but not built; bring it back on a current zlib (shared with PNG, below;
  not the drop's zlib 1.0.4, which has known holes), register it for
  `gzip` and `x-gzip`, then put `gzip` back in `Accept-Encoding`
  (`mkhttp.c`, where it now says `identity`). Check that gzip on top of
  chunked works, and measure decode speed and memory on the IIci.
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
- PNG images. Today they are stubbed: `if.c` recognises PNGs and hands
  them to `il_png_*` stubs in `fe68k.c`, so each shows the broken-image
  icon. The drop has Netscape's glue, `modules/libimg/src/ipng.c` (and
  `png_png.c`, `ipng.h`), which the restructure left out; bring it back
  unchanged, as with `mkfile.c`. Its decoder, `modules/libimg/png`, is
  libpng 0.95 (a 1997 beta) with years of known holes, reachable by any
  page, so don't use it: build a current libpng instead, which still has
  the progressive reader (`png_process_data`) that `ipng.c` uses, and
  adapt the glue to its API. The drop's `modules/zlib` is old too; use a
  current zlib, which could later serve gzip downloads. Check the code
  size and decode speed on the IIci, and that alpha is drawn the way
  transparent GIFs are (`if.c` and `scale.c` have code for PNG alpha).
- WebP images, after PNG, if worth it. HTTP Archive's 2024 Web Almanac
  (Media chapter) puts WebP at 12% of image requests (JPEG 32.4%, PNG
  28.4%, GIF 16.8%, SVG 6.4%, AVIF about 1%), but its crawler is Chrome,
  which asks for WebP; many sites send it only when asked, so a browser
  that doesn't would see less. Don't add `image/webp` to `Accept`, so
  sites keep sending JPEG or PNG where they can, and only decode the WebP
  that comes anyway. It would be a new `iwebp.c` on the pattern of
  `ipng.c`, over libwebp's incremental decoder (`WebPIDecoder`). Use a
  current libwebp (CVE-2023-4863, a heap overflow exploited in browsers,
  was in its lossless decoder). Measure first: lossy WebP is VP8 and
  likely decodes two to three times slower than JPEG on the IIci, and the
  decoder adds perhaps 150-250 KB of code. SVG (a vector renderer) is a
  much bigger job and isn't planned.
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
- `document.cookie`. Netlib ignores `HttpOnly` today, so scripts would see
  those cookies too; hide them from scripts.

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
- Check `claude/completed.md` first: the problem may have been met before.
- When an item is done, move its notes to `completed.md` and leave a line
  for it in the milestone's Done list here.
- Our code must have no warnings under `-Wall -Wextra`.
- Commit only when asked.
