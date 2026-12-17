"""NetScorch's application icon: a wooden telephone pole on fire.

    python3 appicon.py [preview.png] > icons.r

prints the six icon resources (ID 128) that are in cmd/macfe68k/bundle.r.
The art is drawn below as text, one character per pixel; colours are
matched to the 4-bit and 8-bit system palettes. In black and white, the
outlines, glass and the red edge of the fire are black; the wood and the
rest of the fire are white.
"""
import sys
from macrsrc import P4, P8, blit, canvas, hexlines, pack, write_png

COLOURS = {
    "K": (0, 0, 0),         # outline, wires
    "B": (102, 51, 0),      # wood
    "b": (153, 102, 51),    # wood, lit side
    "G": (0, 153, 153),     # glass insulators
    "R": (221, 0, 0),       # fire, outside
    "O": (255, 102, 0),     # fire
    "Y": (255, 255, 0),     # fire, inside
    "W": (255, 255, 204),   # fire, hottest
}
BLACK_IN_1BIT = "KGR"

LARGE = [
    "...............R................",
    "..........R....RR....R..........",
    "..........RR..ROR...RR..........",
    ".........ROR..ROOR.ROR..........",
    ".........ROORROYOR.ROR..........",
    "........ROOORROYYORROOR.........",
    "........ROOYOOOYYOOOYOR.........",
    ".......ROOYYOOYWYOOYYOR.........",
    ".......ROYYYYYWWWYYYYOR.........",
    "..GG...ROYYYYWWWWYYYYOR.....GG..",
    "..GG...RROYYYYWWYYYYORR.....GG..",
    ".KKKKKKRROOYYYYYYOORRKKKKKKKKKK.",
    ".KBBBBBBBRROOOOOORRBBBBBBBBBBBK.",
    ".KKKKKKKKKKRRRRRRKKKKKKKKKKKKKK.",
    "..............KBbK..............",
    "..............KBbK..............",
    "...GG.........KBbK.........GG...",
    "...GG.........KBbK.........GG...",
    "..KKKKKKKKKKKKKKKKKKKKKKKKKKKK..",
    "..KBBBBBBBBBBBBbbBBBBBBBBBBBBK..",
    "..KKKKKKKKKKKKKKKKKKKKKKKKKKKK..",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    "..............KBbK..............",
    ".............KKKKKK.............",
]

SMALL = [
    "......R.........",
    "...R..RR...R....",
    "...RR.ROR.RR....",
    "..ROR.ROYRROR...",
    "..ROORRYYOOOR...",
    "G.ROYYYWWYYOR.G.",
    "GKKROYYWWYYORKKG",
    ".KBBRRRRRRRRBBK.",
    ".KKKKKKbBKKKKKK.",
    "......KbBK......",
    ".GKKKKKbBKKKKKG.",
    "..KBBBBbBBBBBK..",
    "..KKKKKbBKKKKK..",
    "......KbBK......",
    "......KbBK......",
    ".....KKKKKK.....",
]


def nearest(rgb, palette):
    return min(range(len(palette)),
               key=lambda i: sum((a - b) ** 2 for a, b in zip(rgb, palette[i])))


def grids(art):
    w = len(art)
    assert all(len(r) == w for r in art), "rows must be %d wide" % w
    i8 = {c: nearest(v, P8) for c, v in COLOURS.items()}
    i4 = {c: nearest(v, P4) for c, v in COLOURS.items()}
    g1 = [[1 if c in BLACK_IN_1BIT else 0 for c in r] for r in art]
    mask = [[0 if c == "." else 1 for c in r] for r in art]
    g8 = [[i8.get(c, 0) for c in r] for r in art]
    g4 = [[i4.get(c, 0) for c in r] for r in art]
    return g1, mask, g4, g8


def make():
    out = {}
    for art, names in ((LARGE, ("ICN#", "icl4", "icl8")), (SMALL, ("ics#", "ics4", "ics8"))):
        g1, mask, g4, g8 = grids(art)
        out[names[0]] = pack(g1, 1) + pack(mask, 1)
        out[names[1]] = pack(g4, 4)
        out[names[2]] = pack(g8, 8)
    return out


def rez(icons):
    out = []
    for t in ("ICN#", "icl8", "icl4", "ics#", "ics8", "ics4"):
        d = icons[t]
        if t.endswith("#"):
            h = len(d) // 2
            body = "\t{\n%s,\n%s\n\t}" % (hexlines(d[:h], 32, "\t\t"), hexlines(d[h:], 32, "\t\t"))
        else:
            body = hexlines(d, 32, "\t\t")[1:]
        out.append("resource '%s' (128) {\n%s\n};\n" % (t, body))
    return "\n".join(out)


def preview(path, scale=6):
    """The 1-bit, 4-bit and 8-bit icons, large then small."""
    px = canvas(6 * 36 * scale, 36 * scale)
    for i, (art, depth) in enumerate([(LARGE, 1), (LARGE, 4), (LARGE, 8),
                                      (SMALL, 1), (SMALL, 4), (SMALL, 8)]):
        g1, mask, g4, g8 = grids(art)
        w = len(art)
        if depth == 1:
            img = [[(0, 0, 0) if v else (255, 255, 255) for v in r] for r in g1]
        elif depth == 4:
            img = [[P4[v] for v in r] for r in g4]
        else:
            img = [[P8[v] for v in r] for r in g8]
        img = [[img[y][x] if mask[y][x] else None for x in range(w)] for y in range(w)]
        blit(px, img, (i * 36 + 2) * scale, 2 * scale, scale if w == 32 else 2 * scale)
    write_png(path, px)


if __name__ == "__main__":
    sys.stdout.write(rez(make()))
    if len(sys.argv) > 1:
        preview(sys.argv[1])
