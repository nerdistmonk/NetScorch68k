"""Dump NetScorch's Global History: last visit, first visit, count, URL, title.

The file is a Berkeley dbm hash. Each page starts with a count of 16-bit
offsets, in (key, data) pairs; a pair's data sits just before its key.
A record is last(4), first(4), count(4), flags(4), then the title, all
little-endian whatever the machine.
"""
import struct, sys, time
from ab import readfile

name = sys.argv[1] if len(sys.argv) > 1 else "untitled:Global History"
d = readfile(name)
bsize = struct.unpack(">I", d[12:16])[0]
fmt = lambda v: time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(v)) if v else "0"
for p in range(bsize, len(d), bsize):
    page = d[p:p + bsize]
    n = struct.unpack(">H", page[:2])[0]
    if n == 0 or n % 2 or n * 2 + 2 > bsize:
        continue
    offs = struct.unpack(">%dH" % n, page[2:2 + 2 * n])
    end = bsize
    for k, v in zip(offs[0::2], offs[1::2]):
        if not (v < k < end <= bsize) or v - 2 * n < 16:
            break  # overflow or big pair; not used for history
        key, data = page[k:end], page[v:k]
        end = v
        last, first, count, _flags = struct.unpack("<4I", data[:16])
        title = data[16:].split(b"\0")[0].decode("mac_roman")
        print(fmt(last), fmt(first), count, key.rstrip(b"\0").decode("mac_roman"), title)
