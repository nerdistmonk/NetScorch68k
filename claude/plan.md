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

- System 7.5.3 or later, with Open Transport; tested here on 7.6.1. The
  user has also run it on 7.5.3 and 8.1 (lightly: DuckDuckGo loads).
  It needs Open Transport, so older systems without it are out.
- Minimum: a Mac IIci (68030, 25 MHz). Tested only in Basilisk68k's IIci
  setting (there is no real machine).
- Reference: a Quadra 650 (68040, 33 MHz).
- Basilisk68k's speed limit matches both, so emulator timings count.
- HTTPS speed: a full handshake takes about 20 s on the IIci and 5 s on
  the Quadra 650, and a page with images on several hosts multiplies
  that. Connection reuse and session resumption (one full handshake for
  a page's images on one host) cut slashdot.org on the IIci from 56 s
  to 30 s.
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
  JavaScript engine has been removed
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

**Where we are:** milestones 0 (foundation), 1 (a browser you can
use on plain HTTP, with full HTML 4.01) and 2 (HTTPS) are done, and so
are native CSS, UTF-8 pages and PNG images from milestone 3, HTML5
markup (read the HTML5 parsing way) and XHTML. The JavaScript engine
is out of the build (milestone 4 started). The user's site list is
recorded and replays to the emulator without crashes; what's left open
is in "Open bugs". Setting up a machine and the test loop are in
`claude/test.md`; notes on finished work are in `claude/completed.md`.

Still open from milestone 1: the download disk-full alert has never been
seen, as no test fills the disk. Not planned: ACCESSKEY, HTTP/2 and
HTTP/3 (see `unimplemented.md`), and HTTP pipelining (optional in the
RFC, broken in practice).

### 2. HTTPS: upkeep

Done (`completed.md`). Rerun `network/ssl/mkroots.sh` every few months,
as Mozilla adds and removes roots, and refresh
`network/ssl/intermediates.pem` from CCADB when CAs add issuing CAs
(Let's Encrypt and Google rotate theirs yearly).

### 3. The modern web, readably

- WebP images, if worth it. HTTP Archive's 2024 Web Almanac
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
- Real frames (after 1.0; frame links are done, see `completed.md`):
  the front end has no child windows (`FE_MakeGridWindow` is a stub).
- Bookmarks (the menu is done, see `completed.md`): an editor window to
  rename, reorder and delete, then folders (after 1.0).
- Hotline (1997 Mac chat and file servers, still run today, mostly
  Mobius, MIT): trackers and files only. A new netlib
  protocol module like FTP's: `hotline://` logs in (guest or a
  user/password), shows folders as a generated listing, and downloads
  over the transfer connection (port 5501); a tracker's server list is a
  page of `hotline://` links. Optional TLS (Mobius, ports 5600/5601)
  through BearSSL. Not chat, messages, news, boards or uploads: those
  need live windows, and NetScorch is a browser, not Communicator.
  Written from the protocol description (no GPL code); tested against a
  local Mobius server. (Done, trackers included; only TLS is left.)

**Exit test:** log in to a site on the test list and read UTF-8 articles
with correct punctuation.

#### CSS

CSS1 and the cheap CSS 2.1 parts, including all four combinators, are
done (see `completed.md`). What's left out on purpose, and why, is in
`unimplemented.md`. A large sheet is slow on the IIci
(Bootstrap 3's 146 KB takes 7.3 s to parse); left as is.

### 4. Working without JavaScript

NetScorch is a no-JavaScript browser, for good (`unimplemented.md`,
"JavaScript"). Left to do so pages work well with scripts off:

- No highlight on a picked picture in DuckDuckGo's bot challenge
  (`testpages/ddgchallenge.html`): `:checked` isn't supported.
- Hidden SELECT and TEXTAREA are left out of their forms.
- Test Return in search.yahoo.com's search field (its only button is
  `type=button`).
- Decide on the Referer header: links and forms send none, but the 1998
  image code sets one (not checked at run time).

**Exit test:** pages on the test list that offer a no-script version
(Wikipedia, news sites) read properly, and `javascript:` links do
nothing.

### 5. Release 1.0

- Memory and speed tuning on the IIci setting.
- Ship the user guide, `docs/NetScorch Read Me` (CR line endings), with the
  app, as a TEXT file; keep it in step with the app.
- A real default home page: it stays the test server
  (`prefs68k.c`, `http://10.0.2.2:8000/`) until the work is mostly done,
  as testing needs it. Then update the guide's "Getting started".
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

## Open decisions

- **Ideas from the web tech review (Dec 2026)**, with the user, for
  after 1.0: render RSS/Atom feeds as a page of headlines (makes news
  sites usable on a 68030); a small Markdown to HTML converter for
  READMEs; more CSS (`var()`, `max-width`, `rgba()`/`hsl()`, `:not()`;
  check what the CSS code already parses first).

## Open bugs (real sites, December 2026)

Real pages are replayed to the emulator from recordings (see Testing).
Confirm each bug before fixing.

- Each reload of Wikipedia's Terminator 2 article still loses about 45K
  of memory. Minor; not yet investigated.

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
