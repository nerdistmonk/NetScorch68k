"""Draw 'cicn' (colour icon) resources, each in colour then in black and
white, to see what a cicn looks like on both kinds of screen.

    python3 cicn.py FILE ID [ID...] out.png

FILE is looked up in the 1998 drop if relative, e.g.
cmd/macfe/rsrc/navigator/ArtworkRat.rsrc.rsrc 316 317 318 319 320.
"""
import struct, sys
from macrsrc import blit, canvas, resources, write_png


def parse(d):
    """(width, height, depth, colour rows, black-and-white rows)."""
    rb = struct.unpack(">H", d[4:6])[0] & 0x3FFF
    t, l, b, r = struct.unpack(">4h", d[6:14])
    depth = struct.unpack(">h", d[32:34])[0]
    mrb = struct.unpack(">H", d[54:56])[0]
    brb = struct.unpack(">H", d[68:70])[0]
    h, w = b - t, r - l
    o = 82
    mask = d[o:o + mrb * h]; o += mrb * h
    bw = d[o:o + brb * h]; o += brb * h
    n = struct.unpack(">h", d[o + 6:o + 8])[0] + 1
    ct = {}
    for k in range(n):
        v, R, G, B = struct.unpack(">4H", d[o + 8 + k * 8:o + 16 + k * 8])
        ct[v] = (R >> 8, G >> 8, B >> 8)
    o += 8 + n * 8
    pix = d[o:o + rb * h]
    on = lambda x, y: (mask[y * mrb + x // 8] >> (7 - x % 8)) & 1

    def colour(x, y):
        bit = x * depth
        v = (pix[y * rb + bit // 8] >> (8 - depth - bit % 8)) & ((1 << depth) - 1)
        return ct.get(v, (255, 0, 255))

    def mono(x, y):
        return (0, 0, 0) if (bw[y * brb + x // 8] >> (7 - x % 8)) & 1 else (255, 255, 255)
    col = [[colour(x, y) if on(x, y) else None for x in range(w)] for y in range(h)]
    bwi = [[mono(x, y) if on(x, y) else None for x in range(w)] for y in range(h)]
    return w, h, depth, col, bwi


path, ids, out = sys.argv[1], [int(i) for i in sys.argv[2:-1]], sys.argv[-1]
R = resources(path)
imgs = []
for i in ids:
    name, d = R[("cicn", i)]
    w, h, depth, col, bwi = parse(d)
    print(i, '"%s"' % name, "%dx%d" % (w, h), "depth", depth)
    imgs += [col, bwi]
scale = 6
px = canvas(sum(len(im[0]) + 4 for im in imgs) * scale, (max(len(im) for im in imgs) + 4) * scale)
x = 2
for im in imgs:
    blit(px, im, x * scale, 2 * scale, scale)
    x += len(im[0]) + 4
write_png(out, px)
