"""Find memory leaks in NetScorch by reading its heap from the host.

Reads guest RAM through /proc/<pid>/mem (run as root), so the guest keeps
running and needs no gdb. See test.md, Debugging, "Memory leaks".

    python3 heapsnap.py find         # run just before LAUNCH; records the zone
    python3 heapsnap.py about        # the About box's free figure, in K
    python3 heapsnap.py snap OUT.pk  # save every live malloc object
    python3 heapsnap.py diff A B C   # objects new in B still alive in C

For `diff`, snap after a load (A), after a reload (B) and after another
reload (C). Objects allocated during the first reload that survive the
next one unchanged are the leak; they're listed by size class with
sample contents, so the strings show what leaked.
"""
import collections, os, pickle, struct, subprocess, sys, time

BINARY = "/root/work/basilisk68k/build/release/basilisk68k"
ZONE_FILE = "/tmp/heapsnap.zone"
# malloc68k size classes; objects of 256 bytes or less live in 2048-byte pages
CLASSES = [8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256]


def open_guest():
    base = next(int(l.split()[0], 16) for l in subprocess.run(
        ["nm", BINARY], capture_output=True, text=True).stdout.splitlines()
        if l.endswith(" RAMBaseHost"))
    pid = int(subprocess.run(["pgrep", "-x", os.path.basename(BINARY)],
                             capture_output=True, text=True).stdout.split()[0])
    f = open("/proc/%d/mem" % pid, "rb", 0)

    def rd(a, k):
        f.seek(a)
        return f.read(k)
    ram = struct.unpack("<Q", rd(base, 8))[0]
    return lambda a, k: rd(ram + a, k)


def g32(rd, a):
    return struct.unpack(">I", rd(a, 4))[0]


def objects(rd):
    """Yield (size class, address, bytes) for each live malloc object.
    Class 99 is a large block straight from the Memory Manager."""
    zone = int(open(ZONE_FILE).read())
    bklim = g32(rd, zone)
    mem = rd(zone, bklim - zone)

    def m32(a):
        return struct.unpack(">I", mem[a - zone:a - zone + 4])[0]
    p = 0x34
    while zone + p < bklim:
        size = struct.unpack(">I", mem[p + 4:p + 8])[0]
        if size < 12:
            sys.exit("heap walk lost at %08x" % (zone + p))
        tag, corr, body = mem[p] & 0xC0, mem[p + 3], p + 12
        n = size - 12 - corr
        base = zone + body
        if tag == 0x40 and n == 2048:
            # page header: prev, next, free, bump, end, live (u16), cls (u16)
            free_ptr, bump = m32(base + 8), m32(base + 12)
            cls = struct.unpack(">H", mem[body + 22:body + 24])[0]
            if cls < len(CLASSES) and m32(base + 24) == base:
                free = set()
                while free_ptr and len(free) < 600:
                    free.add(free_ptr)
                    free_ptr = m32(free_ptr)
                a = base + 24  # each slot: owner word (page address), object
                while a < bump:
                    if a + 4 not in free:
                        yield cls, a + 4, mem[a + 4 - zone:a + 4 - zone + CLASSES[cls]]
                    a += 4 + CLASSES[cls]
        elif tag == 0x40 and n > 4:
            yield 99, base + 4, mem[body + 4:body + n]
        p += size


def strings(d, k=3):
    out, cur = [], b""
    for c in d:
        if 32 <= c < 127:
            cur += bytes([c])
        else:
            if len(cur) >= 6:
                out.append(cur.decode())
            cur = b""
    if len(cur) >= 6:
        out.append(cur.decode())
    return out[:k]


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "diff":
        a, b, c = (pickle.load(open(x, "rb")) for x in sys.argv[2:5])
        leak = [k for k in b if k not in a and c.get(k) == b[k]]
        by = collections.defaultdict(list)
        for k in leak:
            by[k[1]].append(k)
        total = 0
        for cls in sorted(by, key=lambda x: -len(by[x])):
            size = CLASSES[cls] if cls < len(CLASSES) else None
            ks = by[cls]
            nbytes = sum(len(b[k]) for k in ks)
            total += nbytes
            print("class %s: %d objects, %d bytes" % (size or "large", len(ks), nbytes))
            for k in ks[:5]:
                print("   %08x %s %s" % (k[0], b[k][:16].hex(), strings(b[k])))
        print("total %d objects, %d K" % (len(leak), total // 1024))
        return
    rd = open_guest()
    if cmd == "find":
        for _ in range(4000):
            if rd(0x910, 10)[1:10] == b"NetScorch":  # CurApName
                z = g32(rd, 0x2AA)  # ApplZone
                open(ZONE_FILE, "w").write(str(z))
                print("zone %08x" % z)
                return
            time.sleep(0.005)
        sys.exit("NetScorch didn't start")
    if cmd == "about":
        z = int(open(ZONE_FILE).read())
        bk, fr, lim = g32(rd, z), g32(rd, z + 12), g32(rd, 0x130)
        grow = max(lim - bk, 0)
        print("free %d K of %d K" % ((fr + grow) // 1024, (lim - z) // 1024))
        return
    if cmd == "snap":
        snap = {(a, cls): d for cls, a, d in objects(rd)}
        pickle.dump(snap, open(sys.argv[2], "wb"))
        print("%d objects" % len(snap))
        return
    sys.exit(__doc__)


main()
