#!/usr/bin/env python3
"""Log every entry to the named NetScorch functions, in order.

    python3 fntrace.py LOG FUNC...

Steps (as for fnhits.py):
1. Start the emulator with --gdb-port 1234 and start this at once (the
   emulator waits for gdb). The stub takes ONE connection: once this
   detaches, restart the emulator to trace again.
2. Wait for the bridge, launch NetScorch, then `touch LOG.go`. The script
   finds the code segments in guest RAM and sets the breakpoints.
3. Each hit appends "N name a1 a2 a3 a4" to LOG (the first four long
   arguments on the stack, in hex), up to 3000 hits.
4. `touch LOG.exit` ends it. If NetScorch then hits a breakpoint (also
   while hung in a loop that calls one), the script writes ExitToShell
   (A9F4) at that PC, so NetScorch quits cleanly, and detaches.
   Otherwise it just detaches.
"""
import os, re, socket, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
# fnhits.py runs main() on import; take only its helpers
_src = open(os.path.join(HERE, "fnhits.py")).read().split("\ndef main")[0]
_g = {"__file__": os.path.join(HERE, "fnhits.py")}
exec(compile(_src, "fnhits.py", "exec"), _g)
Remote, guest_ram, pkt, T, ELF = (_g[k] for k in
                                  ("Remote", "guest_ram", "pkt", "T", "ELF"))
MAX_HITS = 3000


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    log, names = sys.argv[1], sys.argv[2:]

    def out(*a):
        with open(log, "a") as f:
            print(*a, file=f, flush=True)

    r = Remote()
    r.s.sendall(b"+")
    r.cmd(b"?")
    r.s.sendall(pkt(b"c"))
    out("running")
    while not os.path.exists(log + ".go"):
        time.sleep(0.5)
    r.stop()

    secs = {}
    rd = subprocess.run([T + "readelf", "-SW", ELF], capture_output=True,
                        text=True).stdout
    for line in rd.splitlines():
        m = re.search(r"\]\s+(\.code\d+)\s+PROGBITS\s+([0-9a-f]+)\s+"
                      r"([0-9a-f]+)\s+([0-9a-f]+)", line)
        if m:
            secs[m.group(1)] = tuple(int(m.group(i), 16) for i in (2, 3, 4))
    data, ram = open(ELF, "rb").read(), guest_ram(r)
    bases = []
    for va, off, sz in secs.values():
        if sz < 0x1000:
            continue
        for k in range(0x400, sz - 64, 0x777):
            hits = [m.start() for m in
                    re.finditer(re.escape(data[off + k:off + k + 32]), ram)]
            if len(hits) == 1:
                bases.append((va, hits[0] - k, sz))
                break

    bp = {}
    nm = subprocess.run([T + "nm", ELF], capture_output=True, text=True).stdout
    for line in nm.splitlines():
        p = line.split()
        if len(p) == 3 and p[2] in names:
            a = int(p[0], 16)
            for va, b, sz in bases:
                if va <= a < va + sz:
                    g = b + a - va
                    bp[g] = p[2]
                    r.cmd(b"Z0,%x,2" % g)
    out("breakpoints", len(bp), "missing", set(names) - set(bp.values()))

    n = 0
    r.s.sendall(pkt(b"c"))
    while True:
        r.s.settimeout(1.0)
        try:
            r.recv()
        except socket.timeout:
            if os.path.exists(log + ".exit"):
                r.s.settimeout(None)
                r.stop()
                out("stopped at", hex(r.regs()[17]), "(no patch)")
                r.s.sendall(pkt(b"D"))
                break
            continue
        r.s.settimeout(None)
        g = r.regs()
        pc = g[17]
        n += 1
        name = bp.get(pc, hex(pc))
        if os.path.exists(log + ".exit") and pc in bp:
            for a in bp:
                r.cmd(b"z0,%x,2" % a)
            out("exit patch at", name, r.cmd(b"M%x,2:a9f4" % pc))
            r.s.sendall(pkt(b"c"))
            time.sleep(1)
            r.stop()
            r.s.sendall(pkt(b"D"))
            break
        if n <= MAX_HITS:
            a = r.mem(g[15] + 4, 16)
            args = ["%x" % int.from_bytes(a[i:i + 4], "big")
                    for i in range(0, 16, 4)]
            out(n, name, *args)
        r.s.sendall(pkt(b"c"))
    out("done")


if __name__ == "__main__":
    main()
