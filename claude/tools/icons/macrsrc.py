"""Shared helpers for the icon tools: resource forks, icon bitmaps, the
Mac system palettes, PNG previews and Rez output.

Netscape's artwork is in the June 1998 source drop (not in the repo; see
plan.md). Its resource files are AppleDouble files ending in .rsrc.rsrc
once unpacked with unar. $NS1998 names the drop's mozilla folder.
"""
import os, struct, zlib

NS1998 = os.environ.get("NS1998", "/tmp/drop/Mac Mozilla Source/mozilla")
ARTWORK_RAT = "cmd/macfe/rsrc/navigator/ArtworkRat.rsrc.rsrc"
COMMUNICATOR = "cmd/macfe/rsrc/communicator/Communicator.rsrc.rsrc"

BACKDROP = (200, 230, 255)  # shows where an icon is transparent
FRAME = (160, 160, 160)


def resource_fork(path):
    """The resource fork of an AppleDouble or MacBinary file."""
    if not os.path.isabs(path) and not os.path.exists(path):
        path = os.path.join(NS1998, path)
    d = open(path, "rb").read()
    if d[:4] == b"\x00\x05\x16\x07":
        for i in range(struct.unpack(">H", d[24:26])[0]):
            eid, off, ln = struct.unpack(">III", d[26 + i * 12:38 + i * 12])
            if eid == 2:
                return d[off:off + ln]
        return b""
    dl, rl = struct.unpack(">II", d[83:91])
    start = 128 + (dl + 127) // 128 * 128
    return d[start:start + rl]


def resources(path):
    """{(type, id): (name, data)} for every resource in a file."""
    f = resource_fork(path)
    out = {}
    if len(f) < 16:
        return out
    doff, moff, _, mlen = struct.unpack(">IIII", f[:16])
    m = f[moff:moff + mlen]
    tl, nl = struct.unpack(">HH", m[24:28])
    t = m[tl:]
    for i in range(struct.unpack(">H", t[:2])[0] + 1):
        typ, cnt, ro = struct.unpack(">4sHH", t[2 + i * 8:10 + i * 8])
        for j in range(cnt + 1):
            rid, no, _a, o3 = struct.unpack(">hHB3s", t[ro + j * 12:ro + j * 12 + 8])
            off = doff + int.from_bytes(o3, "big")
            ln = struct.unpack(">I", f[off:off + 4])[0]
            name = ""
            if no != 0xFFFF:
                p = m[nl + no:]
                name = p[1:1 + p[0]].decode("mac_roman")
            out[(typ.decode("mac_roman"), rid)] = (name, f[off + 4:off + 4 + ln])
    return out


def unpack(d, w, bits):
    """A w x w bitmap of `bits`-deep pixels as rows of ints."""
    per = 8 // bits
    mask = (1 << bits) - 1
    return [[(d[(y * w + x) // per] >> (bits * (per - 1 - (y * w + x) % per))) & mask
             for x in range(w)] for y in range(w)]


def pack(g, bits):
    per = 8 // bits
    flat = [v for r in g for v in r]
    out = bytearray()
    for i in range(0, len(flat), per):
        b = 0
        for v in flat[i:i + per]:
            b = (b << bits) | v
        out.append(b)
    return bytes(out)


def _palette8():
    lv = [0xFF, 0xCC, 0x99, 0x66, 0x33, 0]
    p = [(r, g, b) for r in lv for g in lv for b in lv][:215]
    ramp = [0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11]
    for c in range(3):
        p += [tuple(v if i == c else 0 for i in range(3)) for v in ramp]
    p += [(v, v, v) for v in ramp]
    return p + [(0, 0, 0)]


P8 = _palette8()  # the standard 8-bit system palette
P4 = [(255, 255, 255), (252, 243, 5), (255, 100, 2), (221, 8, 6), (242, 8, 132),
      (70, 0, 165), (0, 0, 212), (2, 171, 234), (31, 183, 20), (0, 100, 17),
      (86, 44, 5), (144, 113, 58), (192, 192, 192), (128, 128, 128), (64, 64, 64),
      (0, 0, 0)]


def write_png(path, px):
    """Write rows of (r, g, b) tuples as a PNG."""
    h, w = len(px), len(px[0])
    raw = b"".join(b"\0" + bytes(v for c in r for v in c) for r in px)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n"
                           + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def canvas(w, h):
    return [[FRAME] * w for _ in range(h)]


def blit(px, img, ox, oy, scale):
    """Draw img (rows of colours, None for transparent) enlarged by scale."""
    for y, row in enumerate(img):
        for x, c in enumerate(row):
            c = c or BACKDROP
            for a in range(scale):
                r = px[oy + y * scale + a]
                for b in range(scale):
                    r[ox + x * scale + b] = c


def hexlines(b, width, indent):
    return "\n".join('%s$"%s"' % (indent, b[i:i + width].hex().upper())
                     for i in range(0, len(b), width))
