# Not implemented

Spec features NetScorch68k leaves out on purpose, and why.

## HTML 4.01

- **ACCESSKEY** (HTML 4.01 17.11.2): a keyboard shortcut that focuses
  or activates a link or form control. The spec leaves the modifier key
  to the browser, browsers don't agree (Alt on Windows, Control-Option
  on Mac, nothing in many Linux setups), and few pages use it. The
  attribute is parsed and ignored.

## Preferences

- **`mime.table.allow_*`** (Netscape's locks on editing, adding and
  removing helpers): not honoured; the Helpers panel always allows all
  three. They were for administrators locking down installs.
- **Keyboard navigation in the Helpers list**: the list takes clicks
  and double-clicks only, no arrow keys or type-to-select.
