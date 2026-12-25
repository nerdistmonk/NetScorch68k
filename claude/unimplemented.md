# Not implemented

Spec features NetScorch68k leaves out on purpose, and why, plus known
limits on extreme pages.

## Known display limits

Seen in Basilisk II on 23 December 2026; none crashed the browser. The
causes have not been traced.

- **Very long lines in plain-text files**: after a 20,000-character
  line, the next line prints on top of it. 5,000 characters is fine.
- **Very long words**: a 20,000-character word with no spaces draws as
  a garbled pattern. 5,000 characters is fine.
- **Very wide images**: `<img width="70000">` shows an empty box. 5,000
  draws.

## HTML 4.01

- **`TYPE` on `<object>`** (HTML 4.01 13.3): the spec lets a browser skip
  a type it doesn't support without downloading it, and show the fallback
  content. NetScorch fetches the file anyway, so a picture labelled with
  an unknown type still shows (XHTML-Print test `3_10-BF-04`). Real pages
  rarely mislabel, and seeing the picture is usually what was wanted; the
  cost is a possibly wasted download.

- **ACCESSKEY** (HTML 4.01 17.11.2): a keyboard shortcut that focuses
  or activates a link or form control. The spec leaves the modifier key
  to the browser, browsers don't agree (Alt on Windows, Control-Option
  on Mac, nothing in many Linux setups), and few pages use it. The
  attribute is parsed and ignored.

- **Frames** (HTML 4.01 16, `FRAMESET` and `IFRAME`): there are no
  child windows. A `FRAMESET` page shows its `NOFRAMES` content and a
  link to each `FRAME`; an `IFRAME` shows as a link followed by its
  fallback content. `target=` links open in the same window.

- **Height of a line holding only `&shy;`** (HTML 4.01 9.3.3): soft
  hyphens are hidden, so a table row or paragraph with nothing else in it
  collapses, where Chrome keeps a line's height. Real pages all but never
  do this.

- **Hiding multi-line `<SCRIPT src=...>` contents** (W3C test
  `18_2_1-BF-03`): they print unless View > Tidy Page is on. Hiding them
  always would also hide the rest of a page whose script tag is never
  closed, as Chrome does.

## HTML5

- **The `hidden` things** (`<template>`, closed `<dialog>`, etc.): with
  View > Tidy Page off they all show, as without scripts they could never
  be revealed.

- **The rest of the named characters** (HTML 13.5): of HTML5's 2,000 or
  so names, the HTML 4.01 ones, a few others and those for keyboard
  characters are known. The rest print as typed; most are characters the
  Mac's fonts don't have. `&#x80;` isn't read as a euro sign, which
  System 7's fonts predate.

## CSS

NetScorch does CSS1, plus the CSS 2.1 combinators (`>`, `+`, `~`),
attribute selectors, `position: relative` and `inline-block`. These are
left out:

- **Some default spacing**, which CSS 1 doesn't set: `<LI><P>` at the start
  of a nested list gets no blank line above it, and a heading's default
  margin is dropped at the top of a box with a border or padding (a CSS
  margin there is kept).

- **`:checked`** (Selectors 3): a style that follows a ticked box, with
  scripts off. DuckDuckGo's bot challenge
  (`testpages/ddgchallenge.html`) shows no highlight on a picked
  picture.

- **`position: absolute` and `fixed`** (CSS 2.1 9.6): a box placed
  outside the normal flow, on top of other content. The layout engine
  draws each element once, in document order, with nothing to stack
  boxes on top of each other, and scrolling copies the screen image, so
  a `fixed` box would scroll with the page. Pages fall back to the
  normal flow, which is readable.

- **`background-size`** (CSS Backgrounds 3, e.g. `cover`): a background
  is drawn at its own size, tiled from the top left, so a large one
  shows only its upper left part. Stretching it to the window would mean
  resizing the picture every time the window changes, too slow on a 68k
  Mac.

- **Flexbox and grid** (CSS Flexible Box Layout, CSS Grid Layout):
  sizing needs every child measured before any is placed, which the
  1998 one-pass layout can't do; it would be a new layout engine. Items
  fall back to block or inline layout.

- **Transitions and animations** (CSS Transitions, CSS Animations):
  redrawing at frame rate is too slow on a IIci, and the layout engine
  has no partial relayout. Properties take their end value at once.

- **Web fonts** (`@font-face`): each font is a download plus a
  conversion to a Mac font or a TrueType rasteriser, and WOFF2 also
  needs Brotli. That costs time and memory a 68k Mac can't spare.
  `font-family` falls back to the installed fonts.

- **Transforms, filters, shadows, gradients and rounded corners**
  (CSS Transforms, Filter Effects, `box-shadow`, `text-shadow`,
  `linear-gradient()`, `border-radius`): decoration, and each would
  need drawing code QuickDraw doesn't have, run on every redraw. Pages
  show square, flat, unrotated boxes, which read the same.

- **The `rem` unit** (CSS Values 3): left out to be safe. Many `rem`
  sizes suit big modern screens, so a wide box would need sideways
  scrolling to read. Declarations using it are skipped, except in media
  queries, where 1rem is 16px.

- **`rgba()`, `hsl()` and `hsla()` colours** (CSS Color 3): we can't
  draw see-through colours, and the rest wasn't worth adding. The
  declaration is skipped and the normal colour shows.

## Other standards

- **RSS and Atom feeds**: not shown as a page of headlines; a feed
  shows as its raw text. A headline page wouldn't be a big job (a separate
  converter giving each story's title, link and plain-text description,
  without pictures), but the user decided against it (December 2026).
  A feed sent as one very long line is hard to read (see "Very long
  lines" above).

- **Hotline chat, messages, news, message boards and uploads**: they
  need live windows, and NetScorch is a browser.

- **SVG** (W3C Scalable Vector Graphics, both `<img>` and inline
  `<svg>`): drawing shapes from their descriptions on a 68k Mac would
  slow down pages that now simply skip them. A small library such as
  NanoSVG (zlib licence; no text or animation) could rasterise linked
  files if that ever changes.

- **WebP images** (RFC 9649): lossy WebP is VP8, likely two to three
  times slower to decode than JPEG on a IIci, and libwebp would add
  perhaps 150-250 KB of code. NetScorch doesn't ask for `image/webp`,
  so sites that negotiate keep sending JPEG or PNG. If that ever
  changes, use libwebp's incremental decoder (`WebPIDecoder`), from a
  release with the CVE-2023-4863 fix.

- **PNG images over 8000 pixels wide or tall**: libpng refuses them
  (`modules/libpng/ns68k.dfa`). One would take far more time, and at
  full size more memory, than a 68k Mac has to give.

- **JavaScript**: NetScorch is a no-JavaScript browser. Sites that need
  scripts send megabytes of modern (ES2015 and later) code that
  Netscape's JavaScript 1.3 engine, or even SpiderMonkey 1.5, can't
  parse, and a 68030 or 68040 couldn't run it in useful time anyway:
  elinks68k tried QuickJS with libdom and took 233 s for one scripted
  page, asking for 32 MB. Sites that work without scripts (Wikipedia,
  news sites) work better with none than with half-run ones, and
  scripts would cost memory, crashes and security risk. The engine has
  been removed (some headers remain); `NOSCRIPT` content shows instead.
  Two features that ran
  on it go with it:
  - **Proxy auto-config (PAC)**: a `.pac` file is a JavaScript
    function. Only manual proxies work (`network.proxy.type` 1).
  - **JavaScript cookie filters** (`network.cookie.filterName`, a
    Netscape extension): cookies follow the normal cookie prefs.

- **Cookie viewer and per-site cookie lists** (the 1998
  `CookieManagement`): overkill for a 68k browser. Preferences >
  Cookies sets what is accepted and can delete all stored cookies.

- **Certificates in a swappable file** (a `cacert.pem`-style trust store
  beside the app): parsing it would slow the browser further. The roots
  stay built in (`tlsroots.c`).

- **KEYGEN** (Netscape, then HTML5): a form control that generated a
  key pair and submitted the public key, for client certificates. The
  HTML Living Standard removed it and no current browser supports it;
  NetScorch has no key store to put the private key in anyway. The
  tag is parsed as a void element and ignored: nothing is drawn and
  nothing is submitted.

- **PICS** (W3C, 1996): content-rating labels (`<META
  http-equiv="PICS-Label">` or a `PICS-Label` header) for parental
  controls. Nobody labels pages any more, the rating services shut down
  and the W3C retired it, so the code (`lib/libpics`) is removed and the
  labels are ignored like any other unknown META.

- **FTP uploads and active mode** (RFC 959 `STOR`, `PORT`/`EPRT`):
  `ftp:` is read-only, as in current browsers, and uses passive mode
  only; active mode needs the server to connect in, which NAT and
  firewalls block.

- **`about:` URLs other than `about:blank`** (RFC 6694): there are no
  internal pages (`about:cache` and the like), so they give "Location
  (URL) is not recognized".

- **HTTP/2 and HTTP/3** (RFC 9113, RFC 9114): NetScorch speaks
  HTTP/1.1, which every server still accepts. HTTP/2's multiplexing and
  header compression save network round trips, but on a 68k Mac the
  time goes on TLS and layout, so tens of KB of framing code would buy
  little. HTTP/3 runs over QUIC on UDP with TLS 1.3, which BearSSL
  doesn't have. Reusing connections and TLS sessions gets most of the
  gain.

- **TLS 1.3** (RFC 8446): NetScorch speaks TLS 1.2 (BearSSL), which
  nearly every server still accepts (Qualys SSL Pulse, June 2025: 75%
  of top sites offer 1.3, nearly all still take 1.2). On a 68k Mac 1.3
  wouldn't speed up a first connection: the time goes on the same key
  agreement and certificate checks, and it saves one round trip. It
  would slow down reconnecting: 1.2 resumes a session with no
  public-key maths (slashdot.org on the IIci went from 56 s to 30 s),
  while 1.3 servers mostly want a fresh key exchange even when
  resuming. It would also add a second TLS library to the app. If
  1.3-only sites become common, the plan was picotls (MIT) over
  BearSSL's primitives (AES-GCM, ChaCha20-Poly1305, SHA-256/384,
  X25519, P-256, ECDSA, X.509 checks; check that BearSSL has RSA-PSS),
  tried only when a server refuses 1.2. Rejected: Mbed TLS 3 (several
  times larger, unproven on 68k), wolfSSL (GPL) and a home-made client
  (unreviewed security code).

- **XML parsing of web pages and XSLT**: XHTML is read by the lenient
  HTML parser, as browsers do for `text/html`, so a page with one XML
  error still shows instead of blanking. XSLT (XML transformed into a
  page by a stylesheet) is big, almost unused, and being removed from
  Chrome.

## Forms

- **Hidden lists and text boxes with View > Tidy Page**: when it is
  ticked, `SELECT` and `TEXTAREA` under `display: none` are left out of
  their forms. With it off (the default) they show and submit. A first
  fix hid visible controls and was rejected.

## Bookmarks

- **Bookmark editor and folders**: there is no window to rename or
  reorder bookmarks, and no folders.

## Preferences

- **`mime.table.allow_*`** (Netscape's locks on editing, adding and
  removing helpers): not honoured; the Helpers panel always allows all
  three. They were for administrators locking down installs.
- **Keyboard navigation in the Helpers list**: the list takes clicks
  and double-clicks only, no arrow keys or type-to-select.
