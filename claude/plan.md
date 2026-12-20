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

**Where we are:** milestones 0 (foundation) and 1 (a browser you can
use on plain HTTP, with full HTML 4.01) are done, and so is native CSS
from milestone 3. Milestone 2 (HTTPS) is next. Setting up a fresh machine is in
`claude/test.md`; the AppleBridge test loop is under Testing below.
Notes on finished work are in `claude/completed.md`.

Still open from milestone 1: the download disk-full alert has never been
seen, as no test fills the disk. Not planned: ACCESSKEY
(`unimplemented.md`), HTTP pipelining (optional in the RFC, broken in
practice), HTTP/2 and HTTP/3.

### 2. HTTPS

elinks68k (nerdistmonk/elinks68k) already does this on the same machines,
so we follow it.

Done right from the start: certificate checks and the random pool are in
from the first HTTPS load, not added afterwards. Order of work:

1. BearSSL in the Mac build and the host harness, warning-free (analyzer
   and ASan/UBSan too), not position-independent on the Mac.
2. Trust anchors: a C file from curl's root bundle (`brssl ta`), with a
   script to regenerate it (`network/ssl/mkroots.sh`; rerun it every few
   months, as Mozilla adds and removes roots).
3. Random pool and seed file; no entropy means no TLS.
4. The netlib glue (record pump, SNI, name and date checks, the time for
   each check in UTC, the seed from `NET_RandBytes`), first in
   `nethost` on Linux against a local test CA with good, wrong-name,
   expired and self-signed servers, under ASan/UBSan, plus a stress build
   that forces short reads and blocked writes (as elinks68k did). Done,
   with https through a proxy's CONNECT tunnel too.
5. The certificate error page and its "load anyway" choice. Loading
   anyway trusts that certificate for that host until NetScorch quits
   (kept in memory only; nothing saved). Done.
6. On the Mac: the entropy sources, then the exit-test servers in the
   emulator; handshake times on the IIci and Quadra 650. Entropy, the
   seed file, the emulator tests, the times and the Trusted Certificates
   folder are done; left: real sites, which need a machine with
   internet.
7. Session resumption and connection reuse, measured before and after.
8. The secure mark, the insecure-image check, secure cookies and the SSL
   proxy field. An `http:` image on an HTTPS page loads in the clear and
   drops the page's secure mark (no upgrade to `https:`, which costs a
   handshake per host). An `https:` image with a bad certificate shows the
   broken-image icon; only the page itself offers "load anyway".
9. TLS 1.3 with picotls (below).

- **Library:** BearSSL (MIT), as vendored in elinks68k's
  `third_party/bearssl`: commit `7bea48e` (2026-04-06), the newest
  upstream. TLS 1.2 at most; TLS 1.3 comes later, with picotls (below).
  Rejected: MacSSL (a proof-of-concept Mbed TLS 2 port for CodeWarrior:
  TLS 1.1, two RSA-CBC suites, one built-in root).
- **Speed, measured by elinks68k** with the emulator's speed limit on: an
  HTTPS connection with the full certificate chain checked takes about 30 s
  on a IIci and 10 s on a Quadra 650. Session resumption and connection
  reuse are the ways to cut that.
- **Netlib:** plug BearSSL into the HTTPS path in place of the security
  stubs, with a non-blocking record pump on NSPR sockets. Server name
  indication (SNI) on.
- **Certificates:** the standard root certificate bundle (curl's extract),
  turned into a C file with BearSSL's `brssl ta`, plus any certificates in
  the `Trusted Certificates` folder beside the app (CA or server
  certificates, DER or PEM). Check names and dates. A failed check shows a clear
  error page, with a choice to load anyway.
- **Random numbers:** a pool fed by `Microseconds`, `TickCount`, mouse, key
  and network timing, saved as a seed file ("Random Seed", in the
  application's folder with the cookies) between runs. With too little
  entropy, refuse TLS rather than guess.
- **Time:** Retro68's `time()` is the Mac's local time, not UTC, so BearSSL
  is built without a clock (`BR_USE_UNIX_TIME=0`) and the glue sets each
  check's time: the Mac clock less the Map control panel's offset
  (`ReadLocation`, `gmtDelta`). A check without a time fails.
- **Build pitfall found by elinks68k:** BearSSL must not be built as
  position-independent code on the Mac (68k PIC crashes).
- A padlock or "Secure" mark in the window. Check the insecure-image
  icon (an HTTP image on an HTTPS page), which hasn't been seen yet.
- An SSL proxy field in the Proxies panel of Preferences.
- **Licence:** elinks68k's glue code is GPL and can't go into this NPL
  source. We copy BearSSL and the approach, and write our own glue.
- **TLS 1.3, once the above works:** picotls (MIT) for 1.3, with
  BearSSL's primitives as its crypto (AES-GCM, ChaCha20-Poly1305,
  SHA-256/384 for HKDF, X25519, P-256, ECDSA, X.509 chain checks). Try
  1.3 first, fall back to BearSSL's TLS 1.2. Check that our BearSSL has
  RSA-PSS, which TLS 1.3 requires. Rejected: Mbed TLS 3 (several times
  larger, unproven on 68k), wolfSSL (GPL) and a home-made TLS 1.3 client
  (unreviewed security code).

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
  fields (today they only append and backspace), list drag-select.
- Frames (`FRAMESET`) and `IFRAME`: the front end has no child
  windows yet (`FE_MakeGridWindow` is a stub), so IFRAME shows its
  fallback content.
- Bookmarks menu.
- `gophers://` once HTTPS is in.
- Hotline (1997 Mac chat and file servers, still run today, mostly
  Mobius, MIT): trackers and files only, after milestone 2. A new netlib
  protocol module like FTP's: `hotline://` logs in (guest or a
  user/password), shows folders as a generated listing, and downloads
  over the transfer connection (port 5501); a tracker's server list is a
  page of `hotline://` links. Optional TLS (Mobius, ports 5600/5601)
  through BearSSL. Not chat, messages, news, boards or uploads: those
  need live windows, and NetScorch is a browser, not Communicator.
  Written from the protocol description (no GPL code); tested against a
  local Mobius server.

**Exit test:** log in to a site on the test list and read UTF-8 articles
with correct punctuation.

#### CSS

CSS1 and the cheap CSS 2.1 parts, including all four combinators, are
done (see `completed.md`). What's left out on purpose, and why, is in
`unimplemented.md`. A large sheet is slow on the IIci
(Bootstrap 3's 146 KB takes 7.3 s to parse); left as is.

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
- **TLS 1.3-only servers** can't be reached until picotls is in
  (milestone 2's last step). They are few today: in June 2025 Qualys SSL
  Pulse had 75% of top sites offering 1.3, nearly all still taking 1.2.
- **Modern pages.** The goal is CSS1 plus a few CSS 2.1 parts (milestone
  3, "CSS"); no flexbox or grid. Pages built on those will look plain,
  and heavy sites may be unusable. The test list defines what must work.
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

- Our code is in `cmd/macfe68k`. Fix Netscape's code in place where it
  can be fixed; replace a part outright when its 1998 design can't do the
  job (as with CSS).
- Confirm a bug in the emulator before fixing it (`claude/test.md`).
- Keep tests short: host harness first, the uncapped Quadra next, the
  speed-limited settings only for timings the user asked for (see "Keep
  tests short" in `claude/test.md`).
- Check `claude/completed.md` first: the problem may have been met before.
- When an item is done, move its notes to `completed.md` and remove it
  from here.
- Every build must be warning-free under `-Wall -Wextra`, the 1998 code
  included, and so must the analyzer and ASan/UBSan harness builds; fix
  a warning when it appears, never call it "known".
- Commit only when asked.
