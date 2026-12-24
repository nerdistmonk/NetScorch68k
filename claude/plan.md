# NetScorch master plan

## What NetScorch is

A web browser for 68k Macs built with Retro68 GCC. It reaches today's 
web on its own, including HTTPS, with no proxy or helper computer.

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
  that.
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

## Resume here

- No task is in progress. Ask the user which item to take next.
- The toolchain can be found on the MonkDevKit repo.

## Milestones

Each milestone ends with its exit test passing in the emulator.

**Where we are:** milestones 0 (foundation), 1 (plain HTTP and HTML
4.01) and 2 (HTTPS) are done; 3 and 4 are under way. Only what's left is
listed here; notes on finished work are in `claude/completed.md`.

Still open from milestone 1: the download disk-full alert has never been
seen, as no test fills the disk.

### 2. HTTPS: upkeep

Rerun `network/ssl/mkroots.sh` every few months,
as Mozilla adds and removes roots, and refresh
`network/ssl/intermediates.pem` from CCADB when CAs add issuing CAs
(Let's Encrypt and Google rotate theirs yearly).

### 3. The modern web, readably

- Form gaps: list drag-select.
- No sideways scrolling: pages wider than the window (fixed-width tables,
  big pictures, `PRE`) are cut off. Needs a bottom scrollbar, with
  drawing, clicks, selection and form controls following it (mostly
  `cmd/macfe68k/browser.c`). Check scrolling speed on the 68030.

**Exit test:** log in to a site on the test list and read UTF-8 articles
with correct punctuation.

### 4. Working without JavaScript

NetScorch is a no-JavaScript browser by design (`unimplemented.md`,
"JavaScript"). Left to do so pages work well with scripts off:

- No highlight on a picked picture in DuckDuckGo's bot challenge
  (`testpages/ddgchallenge.html`): `:checked` isn't supported.

**Exit test:** pages on the test list that offer a no-script version
(Wikipedia, news sites) read properly, and `javascript:` links do
nothing.

### 5. Release 1.0

- Memory and speed tuning on the IIci setting.
- Ship the user guide, `docs/NetScorch Read Me` (CR line endings), with the
  app, as a TEXT file; keep it in step with the app.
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
  only `rgb()` of these colour forms is parsed today, and `rem` is
  already taken as 16px).

## Open bugs (real sites, December 2026)

Real pages are replayed to the emulator from recordings (see Testing).
Confirm each bug before fixing.

- Each reload of Wikipedia's Terminator 2 article still loses about 45K
  of memory. Minor; not yet investigated.

## Open bugs (CSS 1, December 2026)

The user's notes, none reproduced yet. Confirm each at runtime before
fixing. The CSS 1 spec decides what is right, not any one site.

Retested with layout reports: nothing lost a break after a wrapped line
(4,824 cases) and `medium` measured the same everywhere. A coloured block
ends right under its last line's letters, about 1px above Chrome's, which
CSS1 allows.

Left alone as default styling, which CSS 1 doesn't set:

- `<LI><P>` at the start of a nested list gets no blank line above it.
- A heading's default margin is dropped at the top of a box with a border
  or padding (16px less than Chrome; a CSS margin there is kept).

Box acid test (Acid1, 5.5.26c: `test5526c.htm` with `sec5526c.gif`; user
uploads, not in the repo): passes in the emulator. Boxes match the
reference to within a pixel; lines wrap a little differently, as the fonts
do.

## Open bugs (HTML, December 2026)

From a text comparison with Chrome of the W3C HTML 4.01 test suite, the
HTML 3.2/4/5 sample pages and small probe pages, in the emulator. All
HTML 4.01 elements and named characters are recognised, and no fault
particular to 3.2 showed. Only what is drawn was checked, not clicking or
form submission. Causes not traced. The 3.2 and 4.01 specs are held to
the letter (not looks); HTML5 only has to be readable and sensible.

HTML 4.01:

- `&shy;` is now hidden (words are never split there). Side effect: a
  table row or paragraph holding nothing else collapses, where Chrome
  keeps a line's height.
- `13_3_1-BF-01`: nested `OBJECT`s naming pictures on an `https` server
  that can't be reached lose the rest of the page, though it says
  "Document: Done". With local missing pictures it is complete.
- `18_2_1-BF-03`: the contents of `<SCRIPT src=...>` are printed when
  the script is on an unreachable `https` server. A missing local script
  is handled.

HTML5:

- The `hidden` attribute is ignored.
- `<template>`, a closed `<dialog>` and `<datalist>` show their contents
  (`pa_html5_element` means to hide the first two).
- Many newer named characters print as typed (`&starf;`, `&num;`,
  `&comma;`), as does `&#x80;` (HTML5 reads it as a euro sign).

Not judged: tests whose pictures and frame pages are on w3.org (not in
the user's copy of the suite, and the sandbox can't reach it).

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
