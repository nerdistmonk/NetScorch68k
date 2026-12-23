#!/usr/bin/env python3
"""Writes the gifhost test GIFs into this directory.

deferred.gif  256 colours of noise, LZW with a "deferred clear": the encoder
              keeps sending 12-bit codes after the table is full.
anim.gif      GIF89a animation: a comment, transparency, disposal, a
              sub-rectangle frame, a local colormap and an interlaced frame.
badcode.gif   one good frame, then a frame with an LZW code past the table;
              the error is met while the first frame's delay runs out.
badcode2.gif  that bad frame first, so il_gif_write itself returns the error
              (later frames always wait for a delay to run out first).
trunclzw.gif  cut off in the middle of the image data.
trunccmap.gif second frame has a bigger local colormap and the file ends
              inside it.
zero.gif      0x0 logical screen.
extblocks.gif extension blocks too short or of unknown kinds, and pixel
              values past the end of the colormap.
badfirst.gif  the first LZW code after a clear is not a root code.
bigcode.gif   12-bit root codes, leaving no room in the tables.
offscreen.gif a frame right of the screen, cleared by its disposal method.
"""
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))


def lzw(pixels, min_size, deferred_clear=False):
    clear, eoi = 1 << min_size, (1 << min_size) + 1
    out, acc, nbits = bytearray(), 0, 0

    def emit(code, size):
        nonlocal acc, nbits
        acc |= code << nbits
        nbits += size
        while nbits >= 8:
            out.append(acc & 0xff)
            acc >>= 8
            nbits -= 8

    def reset():
        return {bytes([i]): i for i in range(clear)}, eoi + 1, min_size + 1

    table, avail, size = reset()
    emit(clear, size)
    cur = b""
    for p in pixels:
        nxt = cur + bytes([p])
        if nxt in table:
            cur = nxt
            continue
        emit(table[cur], size)
        if avail < 4096:
            table[nxt] = avail
            avail += 1
            if avail == (1 << size) + 1 and size < 12:
                size += 1
        elif not deferred_clear:
            emit(clear, size)
            table, avail, size = reset()
        cur = bytes([p])
    emit(table[cur], size)
    emit(eoi, size)
    if nbits:
        out.append(acc & 0xff)
    return bytes(out)


def blocks(data):
    out = bytearray()
    for i in range(0, len(data), 255):
        chunk = data[i:i + 255]
        out += bytes([len(chunk)]) + chunk
    return bytes(out + b"\0")


def palette(n, seed):
    return bytes((i * 37 + seed * 11 + c * 85) & 0xff
                 for i in range(n) for c in range(3))


def header(w, h, gct=None):
    flags = 0
    if gct:
        flags = 0x80 | 0x70 | ((len(gct) // 3).bit_length() - 2)
    return b"GIF89a" + struct.pack("<HHBBB", w, h, flags, 0, 0) + (gct or b"")


def gce(disposal=0, delay=0, transparent=None):
    flags = disposal << 2 | (transparent is not None)
    return b"\x21\xf9\x04" + struct.pack("<BHB", flags, delay,
                                         transparent or 0) + b"\0"


def frame(x, y, w, h, pixels, bits, lct=None, interlaced=False,
          deferred=False):
    flags = (0x40 if interlaced else 0)
    if lct:
        flags |= 0x80 | ((len(lct) // 3).bit_length() - 2)
    if interlaced:
        rows = [pixels[r * w:(r + 1) * w] for r in range(h)]
        order = (list(range(0, h, 8)) + list(range(4, h, 8)) +
                 list(range(2, h, 4)) + list(range(1, h, 2)))
        pixels = b"".join(rows[r] for r in order)
    return (b"\x2c" + struct.pack("<HHHHB", x, y, w, h, flags) + (lct or b"")
            + bytes([bits]) + blocks(lzw(pixels, bits, deferred)))


def noise(n, mod, seed):
    v, out = seed, bytearray()
    for _ in range(n):
        v = (v * 1103515245 + 12345) & 0x7fffffff
        out.append((v >> 16) % mod)
    return bytes(out)


def write(name, data):
    with open(os.path.join(HERE, name), "wb") as f:
        f.write(data)


def main():
    write("deferred.gif", header(96, 96, palette(256, 1)) +
          frame(0, 0, 96, 96, noise(96 * 96, 256, 7), 8, deferred=True) +
          b"\x3b")

    w, h = 40, 30
    loop = b"\x21\xff\x0bNETSCAPE2.0\x03\x01\0\0\0"
    stripes = bytes((x // 5 + y // 5) % 4 for y in range(h) for x in range(w))
    hole = bytes(0 if 3 < x < 12 and 3 < y < 12 else 1 + (x + y) % 3
                 for y in range(16) for x in range(16))
    comment = b"\x21\xfe" + blocks(b"made by mkgifs.py")
    write("anim.gif", header(w, h, palette(4, 2)) + loop + comment +
          gce(1, 5, 3) + frame(0, 0, w, h, stripes, 2) +
          gce(2, 5, 0) + frame(10, 6, 16, 16, hole, 2, lct=palette(4, 3)) +
          gce(0, 5) + frame(4, 4, 32, 21, noise(32 * 21, 16, 3), 4,
                           lct=palette(16, 4), interlaced=True) +
          b"\x3b")

    good = gce(0, 1) + frame(0, 0, 8, 8, noise(64, 4, 5), 2)
    # Codes clear, 0, 7: 7 is past the next free code (6).
    bad = (b"\x2c" + struct.pack("<HHHHB", 0, 0, 8, 8, 0) +
           b"\x02\x02\xc4\x01\x00")
    write("badcode.gif", header(8, 8, palette(4, 5)) + good + bad + b"\x3b")
    write("badcode2.gif", header(8, 8, palette(4, 5)) + bad + b"\x3b")

    full = header(32, 32, palette(16, 6)) + frame(
        0, 0, 32, 32, noise(32 * 32, 16, 8), 4)
    write("trunclzw.gif", full[:len(full) // 2])

    small = frame(0, 0, 8, 8, noise(64, 4, 9), 2, lct=palette(4, 7))
    big = frame(0, 0, 8, 8, noise(64, 256, 9), 8, lct=palette(256, 8))
    write("trunccmap.gif", header(8, 8) + gce(0, 1) + small + gce(0, 1) +
          big[:10 + 300])

    write("zero.gif", header(0, 0, palette(2, 0)) +
          frame(0, 0, 1, 1, b"\0", 2) + b"\x3b")

    app = b"\x21\xff\x0bNETSCAPE2.0"
    write("extblocks.gif", header(8, 8, palette(2, 0)) +
          b"\x21\xff\x03NET\0" + b"\x21\xf9\x01\x01\0" +
          app + b"\x01\x01\0" + app + b"\x03\x03\0\0\0" +
          app + b"\x05\x02\x60\x79\xfe\xff\0" +
          frame(0, 0, 8, 8, noise(64, 4, 9), 2) + b"\x3b")

    def raw(w, h, bits, data):
        return (b"\x2c" + struct.pack("<HHHHB", 0, 0, w, h, 0) +
                bytes([bits]) + blocks(data))

    # Codes clear, 6, 6: the first one must be a root code.
    write("badfirst.gif", header(8, 8, palette(4, 0)) +
          raw(8, 8, 2, b"\xb4\x01") + b"\x3b")
    write("bigcode.gif", header(8, 8, palette(4, 0)) +
          raw(8, 8, 12, b"\0\x10\0\0") + b"\x3b")
    # A frame right of the screen whose area is then to be cleared.
    write("offscreen.gif", header(8, 8, palette(4, 0)) +
          frame(0, 0, 8, 8, noise(64, 4, 2), 2) +
          gce(2) + frame(100, 0, 4, 4, noise(16, 4, 3), 2) +
          frame(0, 0, 4, 4, noise(16, 4, 4), 2) + b"\x3b")


if __name__ == "__main__":
    main()
