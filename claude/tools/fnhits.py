"""Log calls to NetScorch functions, with their return value and caller.

Breaks on each named function's final rts through Basilisk68k's gdb stub
and logs d0 (the return value) and the return address, then lets the Mac
carry on. Used to show stubs handing back garbage.

1. Start the emulator with --gdb-port 1234. The Mac waits for gdb, so start
   this script straight away; it connects and lets the Mac boot.
       python3 fnhits.py LOG FUNC [FUNC...]   (or @FILE: names, whitespace)
2. Launch NetScorch, then `touch LOG.go`. The script finds NetScorch's code
   in the guest's RAM, sets the breakpoints and logs "breakpoints N of M".
3. Browse. Each line is "HIT name d0=... ret=...", the first 3 of each
   (name, caller) pair. Map ret with addr2line after subtracting the
   segment base the log shows and adding the segment's address in the .gdb
   file (readelf -S).
4. `touch LOG.stop`: removes the breakpoints and detaches. The emulator
   stops listening once gdb detaches; restart it to connect again. Shut
   the Mac down as usual afterwards.

Every hit stops the Mac for a moment; a function called per image makes
image-heavy pages slow. The bridge may drop while the RAM is read and
reconnects by itself.
"""
import os, re, socket, subprocess, sys, time

T = "/opt/r68/toolchain/bin/m68k-apple-macos-"
ELF = os.path.join(os.path.dirname(__file__), "..", "..", "build", "NetScorch.code.bin.gdb")
RAM = 0x4000000                       # the prefs' 64 MB


def pkt(d):
    return b"$" + d + b"#%02x" % (sum(d) & 255)


class Remote:
    def __init__(self, port=1234):
        self.s = socket.create_connection(("127.0.0.1", port))
        self.buf = b""

    def recv(self):
        while True:
            i = self.buf.find(b"$")
            j = self.buf.find(b"#", i + 1) if i >= 0 else -1
            if i >= 0 and j >= 0 and len(self.buf) >= j + 3:
                d, self.buf = self.buf[i + 1:j], self.buf[j + 3:]
                self.s.sendall(b"+")
                return d
            c = self.s.recv(65536)
            if not c:
                raise EOFError
            self.buf += c

    def cmd(self, d):
        self.s.sendall(pkt(d))
        return self.recv()

    def mem(self, a, n):              # the stub returns at most 256 bytes
        return bytes.fromhex(self.cmd(b"m%x,%x" % (a, n)).decode())

    def regs(self):
        g = bytes.fromhex(self.cmd(b"g").decode()[:18 * 8])
        return [int.from_bytes(g[i * 4:i * 4 + 4], "big") for i in range(18)]

    def stop(self):
        self.buf = b""
        self.s.sendall(b"\x03")
        self.recv()


def guest_ram(r):
    """The guest's RAM, read from the emulator through /proc: the mapping
    whose bytes at 0x800 match the stub's."""
    pid = int(subprocess.run(["pgrep", "-x", "basilisk68k"], capture_output=True,
                             text=True).stdout.split()[0])
    probe = r.mem(0x800, 256)
    with open("/proc/%d/mem" % pid, "rb") as mf:
        for l in open("/proc/%d/maps" % pid):
            lo, hi = [int(v, 16) for v in l.split()[0].split("-")]
            if hi - lo < RAM or "rw" not in l.split()[1]:
                continue
            try:
                mf.seek(lo + 0x800)
                if mf.read(256) == probe:
                    mf.seek(lo)
                    return mf.read(RAM)
            except OSError:
                pass
    raise SystemExit("guest RAM not found")


def main():
    log_path, names = sys.argv[1], []
    for a in sys.argv[2:]:
        names += open(a[1:]).read().split() if a.startswith("@") else [a]
    log = open(log_path, "a")

    def P(*a):
        print(*a, file=log, flush=True)

    r = Remote()
    r.s.sendall(b"+")
    r.cmd(b"?")
    r.s.sendall(pkt(b"c"))
    P("running; touch %s.go once NetScorch is up" % log_path)
    while not os.path.exists(log_path + ".go"):
        time.sleep(0.5)
    r.stop()

    secs = {}
    for l in subprocess.run([T + "readelf", "-SW", ELF], capture_output=True, text=True).stdout.splitlines():
        m = re.search(r"\]\s+(\.code\d+)\s+PROGBITS\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)", l)
        if m:
            secs[m.group(1)] = tuple(int(m.group(i), 16) for i in (2, 3, 4))
    data, ram = open(ELF, "rb").read(), guest_ram(r)
    # Each segment loads at its own base: find a run of its bytes that
    # occurs once in RAM (runs holding relocated addresses won't match).
    bases = {}
    for name, (va, off, sz) in secs.items():
        if sz < 0x1000:
            continue
        for k in range(0x400, sz - 64, 0x777):
            hits = [m.start() for m in re.finditer(re.escape(data[off + k:off + k + 32]), ram)]
            if len(hits) == 1:
                bases[name] = (va, hits[0] - k, sz)
                P("%s at %x" % (name, hits[0] - k))
                break
    syms = {}
    for l in subprocess.run([T + "nm", "-S", ELF], capture_output=True, text=True).stdout.splitlines():
        p = l.split()
        if len(p) == 4 and p[3] in names:
            syms[p[3]] = (int(p[0], 16), int(p[1], 16))
    bp = {}
    for n, (a, sz) in syms.items():
        for va, base, ssz in bases.values():
            if va <= a < va + ssz:
                rts = base + a - va + sz - 2
                if ram[rts:rts + 2] != b"\x4e\x75":
                    P("no rts at the end of", n)
                    continue
                bp[rts] = n
                r.cmd(b"Z0,%x,2" % rts)
    P("breakpoints %d of %d; not found: %s" % (len(bp), len(names), " ".join(sorted(set(names) - set(syms))) or "none"))

    seen = {}
    r.s.sendall(pkt(b"c"))
    while True:
        r.s.settimeout(0.5)
        try:
            r.recv()
        except socket.timeout:
            if os.path.exists(log_path + ".stop"):
                r.s.settimeout(None)
                r.stop()
                for a in bp:
                    r.cmd(b"z0,%x,2" % a)
                r.s.sendall(pkt(b"D"))
                P("detached")
                return
            continue
        r.s.settimeout(None)
        g = r.regs()
        ret = int.from_bytes(r.mem(g[15], 4), "big")
        key = (bp.get(g[17], "?%x" % g[17]), ret)
        seen[key] = seen.get(key, 0) + 1
        if seen[key] <= 3:
            P("HIT %s d0=%08x ret=%x" % (key[0], g[0], ret))
        r.s.sendall(pkt(b"c"))


main()
