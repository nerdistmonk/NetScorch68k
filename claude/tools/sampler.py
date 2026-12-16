"""Sample the guest's PC and a6 call chain through Basilisk68k's gdb port.

Start the emulator with --gdb-port 1234 (no JIT, so the guest runs slower),
then: python3 sampler.py SECONDS INTERVAL [OUTFILE]. Each line is
time, pc, sp and the return addresses up the frame chain. Map them to
functions with m68k-apple-macos-addr2line (see test.md, Debugging).
"""
import socket, sys, time


def pkt(d):
    return b"$" + d + b"#" + b"%02x" % (sum(d) & 0xFF)


class Remote:
    def __init__(self, port=1234):
        self.s = socket.create_connection(("localhost", port))
        self.buf = b""

    def recv(self):
        while True:
            i = self.buf.find(b"$")
            j = self.buf.find(b"#", i)
            if i >= 0 and j >= 0 and len(self.buf) >= j + 3:
                d = self.buf[i + 1:j]
                self.buf = self.buf[j + 3:]
                self.s.sendall(b"+")
                return d
            self.buf += self.s.recv(65536)

    def cmd(self, d):
        self.s.sendall(pkt(d))
        return self.recv()

    def mem(self, a, n):
        return bytes.fromhex(self.cmd(b"m%x,%x" % (a, n)).decode())


dur, every = float(sys.argv[1]), float(sys.argv[2])
out = open(sys.argv[3] if len(sys.argv) > 3 else "samples.txt", "w")
r = Remote()
r.s.sendall(b"+")
r.cmd(b"?")
r.s.sendall(pkt(b"c"))
end = time.time() + dur
while time.time() < end:
    time.sleep(every)
    r.buf = b""
    r.s.sendall(b"\x03")
    r.recv()
    g = bytes.fromhex(r.cmd(b"g").decode()[:18 * 8])
    regs = [int.from_bytes(g[i * 4:i * 4 + 4], "big") for i in range(18)]
    pc, fp, sp = regs[17], regs[14], regs[15]
    chain = []
    for _ in range(25):
        if fp == 0 or fp & 1 or fp > 0x4000000:
            break
        try:
            m = r.mem(fp, 8)
        except Exception:
            break
        nfp, ra = int.from_bytes(m[:4], "big"), int.from_bytes(m[4:], "big")
        chain.append(ra)
        if nfp <= fp:
            break
        fp = nfp
    out.write("%s pc=%x sp=%x %s\n" % (time.strftime("%T"), pc, sp, " ".join("%x" % c for c in chain)))
    out.flush()
    r.s.sendall(pkt(b"c"))
