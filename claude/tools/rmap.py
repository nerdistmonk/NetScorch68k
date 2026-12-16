"""List the resources in a MacBinary file: python3 rmap.py build/NetScorch.bin.

Flags any resource whose data offset is odd (the -192 launch failure).
"""
import struct, sys

d = open(sys.argv[1], "rb").read()
dl, rl = struct.unpack(">II", d[83:91])
r = 128 + (dl + 127) // 128 * 128
f = d[r:r + rl]
do, mo, dlen, ml = struct.unpack(">IIII", f[:16])
print("data %d+%d map %d+%d fork %d" % (do, dlen, mo, ml, len(f)))
m = f[mo:mo + ml]
tlo, nlo = struct.unpack(">HH", m[24:28])
t = m[tlo:]
for i in range(struct.unpack(">h", t[:2])[0] + 1):
    ty, cnt, ro = struct.unpack(">4sHH", t[2 + 8 * i:10 + 8 * i])
    for j in range(cnt + 1):
        e = t[ro + 12 * j:ro + 12 * j + 12]
        rid = struct.unpack(">h", e[:2])[0]
        attr, off = e[4], int.from_bytes(e[5:8], "big")
        ln = struct.unpack(">I", f[do + off:do + off + 4])[0]
        print(ty.decode("mac_roman"), rid, "attr", hex(attr), "off", off, "len", ln, "ODD" if off & 1 else "")
