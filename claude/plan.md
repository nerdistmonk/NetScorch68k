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
seen, as no test fills the disk. Not planned: ACCESSKEY, HTTP/2 and
HTTP/3 (see `unimplemented.md`), and HTTP pipelining (optional in the
RFC, broken in practice).

### 2. HTTPS: upkeep

Rerun `network/ssl/mkroots.sh` every few months,
as Mozilla adds and removes roots, and refresh
`network/ssl/intermediates.pem` from CCADB when CAs add issuing CAs
(Let's Encrypt and Google rotate theirs yearly).

### 3. The modern web, readably

- Form gaps: list drag-select; the `placeholder` attribute isn't shown.
- Real frames (after 1.0; frame links are done, see `completed.md`):
  the front end has no child windows (`FE_MakeGridWindow` is a stub).

**Exit test:** log in to a site on the test list and read UTF-8 articles
with correct punctuation.

#### CSS

A large sheet is slow on the IIci (Bootstrap 3's 146 KB takes 7.3 s to
parse); left as is. What's left out on purpose is in `unimplemented.md`.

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

Found by running Eric Meyer's CSS 1 test suite (127 pages) in the emulator.
The CSS 1 spec decides what is right, not any one site. The suite repeats
every test inside a table cell, and a page passes only if both copies are
right. A cause marked (?) is suspected, not traced.

**Result: 45 of 106 test pages pass, 61 fail.** 5.5.26c couldn't be run: its
test is on a second page (`sec5526c-test.htm`) our copy of the suite lacks.

**The result and list under "Before the fixes" are old.** All 106 pages were
rerun on the committed code; only what follows is still open. Remove the old
list once these are done.

Retest, still open (the hidden-content choice in item 13 stays):

Fixed, checked in the emulator:

- [x] `text-transform: capitalize` capitalized again inside a word split by
  an inline element. 5.4.5.
- [x] A percentage or number `line-height` was inherited as a fixed length.
  5.4.8.
- [x] CSS `width` on `TABLE` was ignored (%, px, inline). 5.5.23.
- [x] A negative `margin-left` was ignored inside a table cell. 5.5.04.
- [x] A percentage `<HR width>` was applied twice (50% showed as 25%, 5% as a
  dot). 4.1.4, 5.2.2.
- [x] `padding: 0` left a list's default indent, and `padding-left` added to
  it. 5.5.26b.

Checked and not bugs:

- 5.5.25d's black lines: the suite's `blank.gif` is missing (broken-image
  outlines).
- 5.5.26's "tall" float: two 50px images, one right under the other.
- 5.5.26b's table beside the floats, which end below the article box; and
  its `H1`, which is the built-in size.

Open. The first five are the user's notes from the lost session; match and
confirm each at runtime before fixing:

- [x] After restarting the Mac, the browser could show a different page's
  saved (cached) copy: temp names come from `TickCount`, which restarts, and
  a new copy overwrote an old one with the same name.
- [ ] Line spacing: blocks inside other blocks could get the wrong spacing.
  Not reproduced since the `line-height` fix above (nested boxes and %, px,
  number and normal values match Chrome).
- [ ] Tables: after a wrapped line, the next item or paragraph can lose its
  line break or gap. Not reproduced (lists, paragraphs, divs, headings and
  boxes, in fixed and self-sizing tables).
- [ ] Tables: one table runs wider than the window (4.1.1: a half-width float
  beside a paragraph in a cell), and the last line in a coloured block sits
  slightly too close.
- [x] Small: CSS `vertical-align: middle` centred an image on the baseline,
  not half an x-height above it. 5.4.4.
- [x] Small: `capitalize` left a word's first letter alone after a bracket
  or quote. 5.4.5.
- [ ] Small: `medium` text comes out at two sizes. Not reproduced: it measures
  the same in every parent size, in and out of tables.
- [ ] A non-floated block's background stops beside a float instead of
  running under it. 5.5.25c.
- [ ] After a negative margin, the next block's background paints over the
  text above. 5.5.01, 5.5.03.

Before the fixes:

Pass: 0.4, 1.2, 1.3, 1.4, 1.5, 1.7, 2.1, 3.1, 3.2, 5.2.2, 5.2.3, 5.2.4, 5.2.5,
5.3.1, 5.3.2, 5.3.3, 5.3.4, 5.3.5, 5.3.7, 5.4.1, 5.4.2, 5.4.6, 5.5.01b,
5.5.03b, 5.5.06, 5.5.06b, 5.5.08, 5.5.08b, 5.5.10, 5.5.11, 5.5.12, 5.5.14,
5.5.15, 5.5.16, 5.5.17, 5.5.18b, 5.5.20b, 5.5.23, 5.5.24, 5.6.3, 5.6.4,
5.6.5, 5.6.6, 6.3, 6.4.

Fail: 1.1, 1.6, 2.3, 2.4, 2.5, 2.6, 4.1.1, 4.1.2, 4.1.4, 4.2, 4.3, 4.4, 4.5,
5.2.6, 5.2.7, 5.3.6, 5.4.3, 5.4.4, 5.4.5, 5.4.7, 5.4.8, 5.5.01, 5.5.02,
5.5.02b, 5.5.03, 5.5.04, 5.5.04b, 5.5.05, 5.5.05b, 5.5.07, 5.5.07b, 5.5.09,
5.5.09b, 5.5.10b, 5.5.11b, 5.5.12b, 5.5.13, 5.5.13b, 5.5.14b, 5.5.15b,
5.5.16b, 5.5.17b, 5.5.18, 5.5.19, 5.5.19b, 5.5.20, 5.5.21, 5.5.21b, 5.5.22,
5.5.22b, 5.5.25, 5.5.25b, 5.5.25c, 5.5.25d, 5.5.26, 5.5.26b, 5.6.1, 5.6.2,
6.1, 6.2, 7.1.

1. **Images with a linked stylesheet** ignore `float` and `vertical-align`.
   Traced: while the sheet loads, `lo_BlockedImageLayout` lays images out
   without a style, and `lo_PartialFormatImage` (layimage.c) never runs
   `lo_EvalStyleSheetAlignment` afterwards. 4.1.4, 5.4.4, 5.5.25, 5.5.25b.
2. **Table cells and coloured or bordered boxes** (?). Such a box is a
   one-cell table inside, so this may be one fault in the second layout
   pass (layrelay.c). Checked with small pages: a span keeps its side
   borders and margins in a plain paragraph and loses them once the
   paragraph has a background.
   - Side margins resize a block but don't move it; top and bottom margins
     are lost and paragraphs run together. 4.1.1, 4.1.2, 5.5.01-5.5.05,
     5.5.21, 6.1, 6.2.
   - `line-height`, `text-indent` and `text-align: right` are ignored. 4.2,
     4.4, 5.2.7, 5.4.7, 5.4.8, 5.5.02, 5.5.04, 5.5.07, 7.1.
   - Inline elements lose left and right margins, padding and borders. All
     the failing `b` pages from 5.5.02b to 5.5.22b.
   - `:first-line` (2.3, 2.5) and `clear` (5.5.26) are ignored, `PRE` loses
     its line breaks (5.3.5), list items run together (1.1), and spaces at
     line ends vanish (5.5.25c).
3. **Lists**: items ignore `margin-top` and lose their bullet when they
   have side margins; text runs off the page. 5.5.01-5.5.05, 5.5.07, 5.5.09.
   A list's background is only behind its text. A floated list (`UL`, `OL`)
   after text goes below the line even when it fits.
4. **`:first-letter`** styles the whole paragraph. 2.4, 2.6. It works in
   `testpages/css1/pe-probe.html`.
5. **Table cells** ignore CSS borders. 5.5.18-5.5.22.
6. **Floated boxes**: padding and border are counted twice in the space a
   float takes up (5.5.25d); `clear` on a float is ignored, and a block
   beside floats with a left margin is pushed off the page (5.5.26b).
7. **A bordered paragraph vanishes**, text included, right after one with a
   50px bottom border. 5.5.13.
8. **Page background**: `HTML`'s isn't drawn (4.5), and `right top` lands
   top left (5.3.6).
9. **Images**: `auto` margins don't centre or right-align them (4.3).
   Padding goes outside the border, and one image changed width on a
   redraw (4.4). An image has one border width, always solid; if the CSS
   widths differ, the space is kept but nothing is drawn.
10. **Text**
    - The last line of a paragraph loses its `line-height`. 4.2, 5.2.7.
    - A parent's underline skips bold and italic children, and takes the
      child's colour. 5.4.3.
    - `text-transform` leaves accented letters alone. 5.4.5.
    - `white-space: nowrap` still wraps. 5.6.2.
    - `font-size: medium` comes out at two sizes. 5.2.6.
11. **`auto` margins** with `width: auto` shrink or shift the block. 4.1.2.
12. The selector `HTML BODY TABLE P` doesn't match. 1.6.
13. Text after an inline element set to `display: block` stays on its line.
    5.6.1. (That page also shows `display: none` text; that is Tidy Page
    being off, by choice.)
14. Coloured or bordered boxes get about 4px of padding nobody asked for.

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
