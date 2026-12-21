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
plugins. JavaScript is never planned (`unimplemented.md`).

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
  netlib (HTTP, cache, cookies), the image library, prefs. Netscape's
  JavaScript (`js/src`, `lib/libmocha`, `modules/libhook`) isn't built
  (561 KB off the app): `cmd/macfe68k/nojs.c` and
  `network/main/mknojs.c` stand in for its entry points, doing what
  Netscape did with JavaScript off, and `prefapi.c` reads the prefs
  scripts with its own small parser.
- **NSPR**: threads, files, and sockets over Open Transport.
- **TLS**: BearSSL under netlib's HTTPS hooks (`network/ssl`).
  Netscape's own security code isn't in this source.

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
from milestone 3, HTML5 markup (read the HTML5 parsing way) and XHTML.
Milestone 2 (HTTPS) is done but for its exit test. The JavaScript engine
is out of the build (milestone 4 started). The user's site list is
recorded and replays to the emulator without crashes; what's left from
it is in "Open bugs". Setting up a machine and the test loop are in
`claude/test.md`; notes on finished work are in `claude/completed.md`.

Still open from milestone 1: the download disk-full alert has never been
seen, as no test fills the disk. Not planned: ACCESSKEY, HTTP/2 and
HTTP/3 (see `unimplemented.md`), and HTTP pipelining (optional in the
RFC, broken in practice).

### 2. HTTPS

Done but for the exit test: BearSSL TLS 1.2 under netlib, trust
anchors and bundled intermediates, the certificate error page, session
resumption, the padlock, mixed content and secure cookies (steps 1 to 8
in `completed.md`). TLS 1.3 is left out (`unimplemented.md`). Upkeep:
rerun `network/ssl/mkroots.sh` every few months, as Mozilla adds and
removes roots, and refresh `network/ssl/intermediates.pem` from CCADB
when CAs add issuing CAs (Let's Encrypt and Google rotate theirs
yearly).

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
- `gophers://` (Gopher over TLS), now that HTTPS is in.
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

Worth doing next (from the Dec 2026 web tech review; check what the CSS
code already parses first): custom properties (`var()`), `max-width`,
`rem`, `rgb()`/`rgba()`/`hsl()`, `:not()`. Approximate flexbox (a row
as inline-blocks, a column as blocks) and grid (stacked blocks).

### 4. Working without JavaScript

NetScorch is a no-JavaScript browser, for good (`unimplemented.md`,
"JavaScript"). The work here is making pages read well with scripts off:

- `NOSCRIPT` content shows (seen in the emulator), and inline scripts,
  `onload` and `onclick` don't run.
- `javascript:` links and buttons do nothing quietly: no error alert,
  no blank page. Not yet: a `javascript:` link shows "This Location
  (URL) is not recognized" (the same before the engine was removed).
- Scripts and handlers in a page are skipped without cost. Already so
  for `<script src>`: nothing is fetched (seen in the emulator).

**Exit test:** pages on the test list that offer a no-script version
(Wikipedia, news sites) read properly, and `javascript:` links do
nothing.

### 5. Release 1.0

- Memory and speed tuning on the IIci setting.
- About box, credits and licence notices (NPL, BearSSL's MIT licence).
- A Read Me: requirements, installing, known limits.
- Packaging as a downloadable app; version numbering.

**Exit test:** a fresh System 7.6 install, the downloaded app, and the full
test list.

## Testing

- `claude/test.md`: emulator setup, build, run and debugging, the
  AppleBridge test loop, recording and replaying real sites, and the
  DNS test rig.
- `claude/testpages/`: local pages for each feature, served to the emulator.
- **The site test list** (the user's, Dec 2026): emaculation.com forum,
  macintoshgarden.org, youtube.com (only to check alien markup doesn't
  break anything), google.com, wikipedia.org, phoronix.com,
  slashdot.org, pcgamer.com, retrogametalk.com, emulation.gametechwiki.com,
  ebay.com, plus the Wikipedia Terminator 2 article. They are recorded
  and replayed to the emulator (`claude/test.md`, "Real sites").
  Cloudflare answers the recorder with a JavaScript check (403) for
  emaculation, gametechwiki and phoronix, so those recordings are the
  check page.

## Risks

- **HTTPS speed.** A full handshake takes about 20 s on the IIci and
  5 s on the Quadra 650. A page with images on several hosts multiplies
  that; connection reuse and session resumption (a page's images on one
  host pay for one full handshake) cut slashdot.org on the IIci from
  56 s to 30 s.
- **TLS 1.3-only servers** can't be reached (`unimplemented.md`). They
  are few today: in June 2025 Qualys SSL Pulse had 75% of top sites
  offering 1.3, nearly all still taking 1.2.
- **Modern pages.** The goal is CSS1 plus a few CSS 2.1 parts (milestone
  3, "CSS"); flexbox and grid only approximated. Pages built on them
  will look plain, and heavy sites may be unusable. The site test list defines what must work.
- **Memory.** Large pages and images may not fit; we need a budget and
  graceful failure ("not enough memory" rather than a crash).
- **The 1998 code.** Untried parts of the engine may need fixing as we
  switch them on.

## Open decisions

- **The memory budget.** Set at a 12 MB partition (16 MB preferred). The
  About box shows free heap now and the lowest since launch; the HTML 3.2
  spec needed about 5.3 MB. With a 16 MB partition, T2 leaves about
  11.5 MB free and the test-list sites 13 to 14 MB, steady over
  reloads; re-check at 12 MB.
- **Cookie controls.** There's no way to see, delete or refuse cookies.
  Netlib has "refuse third-party" and "never accept" settings, but no
  window to set them. The 1998 per-site allow and block lists and the
  cookie viewer (`CookieManagement`) aren't built. Decide whether 1.0
  needs any of these.
- **Idea: certificates in a swappable file.** Ship the trust store
  (roots plus `intermediates.pem`) as a plain `cacert.pem`-style file
  beside the app, so anyone can update it by dropping in a newer copy
  of curl's bundle, with no rebuild; fall back to the built-in
  `tlsroots.c` if the file is missing or broken. Measure parse time at
  IIci speed first; if slow, read it on the first HTTPS load. Raise or
  remove the Trusted Certificates folder's 64-certificate cap too. Goal:
  the browser shouldn't need a developer to keep HTTPS working.
- **Ideas from the web tech review (Dec 2026)**, with the user, for
  after 1.0: render RSS/Atom feeds as a page of headlines (makes news
  sites usable on a 68030); a small Markdown to HTML converter for
  READMEs.

## Open bugs (real sites, December 2026)

Real pages are replayed to the emulator from recordings (see Testing).
Confirm each bug before fixing.

- **In-page Wikipedia JPEGs don't load** (broken-image icon), though
  opening the same thumbnail URL directly works. Ruled out: redirects
  and scaling. The recording runs got a few 429s (rate limited) for
  Wikimedia images, which fits the suspicion that Wikimedia throttles
  clients it can't identify, given our User-Agent `Mozilla/5.0 [en]
  (Macintosh; I; 68K)` (`browser.c` ~2675); the image Accept header
  also has no `*/*` (`mkhttp.c` ~1491). Check the status the image
  requests get in the emulator.
- From milestone 3: no PNG (most broken-image icons on real sites),
  and UTF-8 text as Mac Roman pairs ("×" as "√ó" in Wikipedia's language
  list).
- **Form fields ignore CSS `width` and `height`** (`layform.c` uses
  `size` only); Google's field is 496px wide by CSS but drawn at
  `size=57`. Test page `gform.html`, case 3.
- Waiting on the user: an alert for a missing (404) image. Bing isn't
  checked yet (it needs a recording).

## How to work on it

- Our code is in `cmd/macfe68k`. Fix Netscape's code in place where it
  can be fixed; replace a part outright when its 1998 design can't do the
  job (as with CSS).
- Confirm a bug before fixing it, and the fix after: on the host
  harness for netlib, in the emulator for the rest (`claude/test.md`).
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
