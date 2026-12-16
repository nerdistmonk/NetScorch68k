"""NetScorch's document icon: Netscape's HTML file icon (ID 129, in
ArtworkRat.rsrc in the 1998 source) with the black square Netscape put in
its top-left corner erased.

    python3 docicon.py [preview.png] > icons.r

prints the six icon resources (ID 129), which are the end of
cmd/macfe68k/bundle.r. The preview shows Netscape's icons above ours.
"""
import sys
from macrsrc import ARTWORK_RAT, P4, P8, blit, canvas, hexlines, pack, resources, unpack, write_png

TYPES = ["ICN#", "icl8", "icl4", "ics#", "ics8", "ics4"]


def fix_large(g, edge, page, line):
    """Redraw the page edge and carry the text lines to the left margin."""
    for x in range(3, 20):
        g[0][x] = edge
    for y in range(1, 17):
        g[y][3] = edge
        for x in range(4, 20):
            g[y][x] = page
    for y in (10, 12, 14):
        for x in range(6, 20):
            g[y][x] = line
    for x in range(6, 15):
        g[16][x] = line
    for x in range(17, 20):
        g[16][x] = line


def fix_small(g, page, line):
    for y in range(2, 7):
        for x in range(3, 8):
            g[y][x] = page
    for x in range(3, 9):
        g[4][x] = line
        g[6][x] = line


def make(R):
    """{type: data} for our icons, from Netscape's resources R."""
    out = {}
    d = R[("ICN#", 129)][1]
    g = unpack(d[:128], 32, 1); fix_large(g, 1, 0, 1); out["ICN#"] = pack(g, 1) + d[128:]
    g = unpack(R[("icl8", 129)][1], 32, 8); fix_large(g, 255, 246, 251); out["icl8"] = pack(g, 8)
    g = unpack(R[("icl4", 129)][1], 32, 4); fix_large(g, 15, 0, 13); out["icl4"] = pack(g, 4)
    d = R[("ics#", 129)][1]
    g = unpack(d[:32], 16, 1); fix_small(g, 0, 1); out["ics#"] = pack(g, 1) + d[32:]
    g = unpack(R[("ics8", 129)][1], 16, 8); fix_small(g, 0, 250); out["ics8"] = pack(g, 8)
    g = unpack(R[("ics4", 129)][1], 16, 4); fix_small(g, 0, 13); out["ics4"] = pack(g, 4)
    return out


def rez(icons):
    out = []
    for t in TYPES:
        d = icons[t]
        if t.endswith("#"):
            h = len(d) // 2
            body = "\t{\n%s,\n%s\n\t}" % (hexlines(d[:h], 32, "\t\t"), hexlines(d[h:], 32, "\t\t"))
        else:
            body = hexlines(d, 32, "\t\t")[1:]  # as bundle.r has it
        out.append("resource '%s' (129) {\n%s\n};\n" % (t, body))
    return "\n".join(out)


def image(t, d, mask):
    w = 32 if t in ("ICN#", "icl4", "icl8") else 16
    if t.endswith("#"):
        g = [[(0, 0, 0) if v else (255, 255, 255) for v in r] for r in unpack(d, w, 1)]
    elif t.endswith("4"):
        g = [[P4[v] for v in r] for r in unpack(d, w, 4)]
    else:
        g = [[P8[v] for v in r] for r in unpack(d, w, 8)]
    m = unpack(mask, w, 1)
    return [[g[y][x] if m[y][x] else None for x in range(w)] for y in range(w)]


def preview(path, R, icons, scale=6):
    px = canvas(6 * 36 * scale, 2 * 36 * scale)
    for row, src in enumerate(({t: R[(t, 129)][1] for t in TYPES}, icons)):
        for i, t in enumerate(["ICN#", "icl4", "icl8", "ics#", "ics4", "ics8"]):
            big = t in ("ICN#", "icl4", "icl8")
            mask = R[("ICN#" if big else "ics#", 129)][1][128 if big else 32:]
            d = src[t][:128] if t == "ICN#" else src[t][:32] if t == "ics#" else src[t]
            blit(px, image(t, d, mask), (i * 36 + 2) * scale, (row * 36 + 2) * scale,
                 scale if big else 2 * scale)
    write_png(path, px)


if __name__ == "__main__":
    R = resources(ARTWORK_RAT)
    icons = make(R)
    sys.stdout.write(rez(icons))
    if len(sys.argv) > 1:
        preview(sys.argv[1], R, icons)
