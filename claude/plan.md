# NetScorch plan

**Goal:** a working Netscape browser on 68k System 7, built from the June
1998 Netscape client source with Retro68 GCC, entirely as source code in
this repo.

## Done

- Netscape's code (NSPR, JS engine, JPEG, parser, layout, style, netlib,
  image library, prefs) builds for the 68020 and runs on System 7.
- Networking: HTTP over NSPR sockets on Open Transport.
- The NetScorch app (`cmd/macfe68k/browser.c`): one page window with a
  scroll bar, and File (Open Location, Quit) and Go (Back) menus.
- QuickDraw front end (`qdfe.c`):
  - text and styles;
  - page and table background colours;
  - rules, bullets, table and cell borders;
  - all form controls, drawn and usable;
  - links;
  - scrolling.
- GIF and JPEG images, with transparency.
- Netscape's alerts and confirm dialogs, such as the blocked-port alert.

## Next, in order

1. Make a failed `XP_ASSERT` show its text in an alert and carry on,
   instead of crashing with error type 12.
2. Test what's already written: body `BGCOLOR` repaint, animated GIFs,
   images inside tables, and form submit loading the result page.
3. Status line and Stop: show loading progress, and let Command-. stop a load.
4. Window: resizable, with a grow box; reflow when resized.
5. Form gaps:
   - text fields don't scroll sideways;
   - password fields only support typing at the end and Backspace;
   - no Tab between fields, and Return doesn't submit;
   - `FILE` fields don't work;
   - lists have no drag-select;
   - disabled controls grey only their text.
6. Images still missing: page and cell `BACKGROUND` images, and the
   broken-image and placeholder icons.
7. Frames (`FRAMESET`): `DisplayEdge` does nothing yet, and there is only
   one window.
8. Prefs: load the default prefs and save the user's own.
9. History and bookmarks: a Go menu with recent pages, and a Bookmarks menu.
10. JavaScript in pages: start mocha (the JS runtime) and turn
    `javascript.enabled` on.
11. Character sets: libi18n's Unicode tables come from Mac resources this
    build doesn't have yet.
12. HTTPS: needs real MD5/SHA1 and a TLS library; the free build's security
    module is stubs.

Not planned: mail, news, the editor and Java. They aren't in this source.

## How to work on it

- Our code is in `cmd/macfe68k`. Fix Netscape's code in place, keeping the
  change small.
- Confirm a bug in the emulator before fixing it (`claude/test.md`).
- Our code must have no warnings under `-Wall -Wextra`.
- Commit only when asked.
