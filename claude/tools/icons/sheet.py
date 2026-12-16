"""A contact sheet of the icon families in a resource file, to browse
Netscape's artwork for something to reuse.

    python3 sheet.py FILE large|small FIRST LAST out.png

draws each 256-colour icon with an ID from FIRST to LAST (large: icl8 with
ICN#'s mask; small: ics8 with ics#'s), 12 to a row, and prints each row's
IDs. FILE is looked up in the 1998 drop if relative, e.g.
cmd/macfe/rsrc/communicator/Communicator.rsrc.rsrc.
"""
import sys
from macrsrc import P8, blit, canvas, resources, unpack, write_png

path, size, lo, hi, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
R = resources(path)
big = size.startswith("l")
t8, tm, w = ("icl8", "ICN#", 32) if big else ("ics8", "ics#", 16)
ids = sorted(i for (t, i) in R if t == tm and (t8, i) in R and lo <= i <= hi)
if not ids:
    sys.exit("no %s icons from %d to %d" % (t8, lo, hi))
scale, per_row = (3, 12) if big else (4, 12)
cell = (w + 6) * scale
rows = (len(ids) + per_row - 1) // per_row
px = canvas(per_row * cell, rows * cell)
for k, i in enumerate(ids):
    g = unpack(R[(t8, i)][1], w, 8)
    m = unpack(R[(tm, i)][1][w * w // 8:], w, 1)
    img = [[P8[g[y][x]] if m[y][x] else None for x in range(w)] for y in range(w)]
    blit(px, img, (k % per_row) * cell + 3 * scale, (k // per_row) * cell + 3 * scale, scale)
for r in range(rows):
    print(r, ids[r * per_row:(r + 1) * per_row])
write_png(out, px)
