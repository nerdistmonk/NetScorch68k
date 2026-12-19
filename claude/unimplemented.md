# Not implemented

Spec features NetScorch68k leaves out on purpose, and why.

## HTML 4.01

- **ACCESSKEY** (HTML 4.01 17.11.2): a keyboard shortcut that focuses
  or activates a link or form control. The spec leaves the modifier key
  to the browser, browsers don't agree (Alt on Windows, Control-Option
  on Mac, nothing in many Linux setups), and few pages use it. The
  attribute is parsed and ignored.

## Other standards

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

## Preferences

- **`mime.table.allow_*`** (Netscape's locks on editing, adding and
  removing helpers): not honoured; the Helpers panel always allows all
  three. They were for administrators locking down installs.
- **Keyboard navigation in the Helpers list**: the list takes clicks
  and double-clicks only, no arrow keys or type-to-select.
