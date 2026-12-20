"""Sample the guest's PC from the host, with no gdb and no --gdb-port.

Reads basilisk68k's CPU state (the `regs` struct) and guest RAM through
/proc/<pid>/mem, so the guest isn't stopped and the JIT can stay on (with
the JIT the PC is only updated now and then, so a tight loop may show as
the code that called it). Run as root:

    python3 hostpc.py [SAMPLES] [EMULATOR_BINARY]

Prints the commonest PCs and a6 frame chains (return addresses). Map them
to functions as in test.md, Debugging: find the bytes in
build/NetScorch.code.bin.gdb, then addr2line.
"""
import collections, os, struct, subprocess, sys, time

n = int(sys.argv[1]) if len(sys.argv) > 1 else 300
binary = sys.argv[2] if len(sys.argv) > 2 else \
    "/root/work/basilisk68k/build/release/basilisk68k"
syms = {}
for line in subprocess.run(["nm", binary], capture_output=True,
                           text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3 and p[2] in ("regs", "RAMBaseHost"):
        syms[p[2]] = int(p[0], 16)
pid = int(subprocess.run(["pgrep", "-x", os.path.basename(binary)],
                         capture_output=True, text=True).stdout.split()[0])
f = open("/proc/%d/mem" % pid, "rb", 0)


def rd(a, k):
    f.seek(a)
    return f.read(k)


ram = struct.unpack("<Q", rd(syms["RAMBaseHost"], 8))[0]


def g32(a):
    return struct.unpack(">I", rd(ram + a, 4))[0]


pcs = collections.Counter()
chains = collections.Counter()
for _ in range(n):
    # regstruct: uae_u32 regs[16]; uae_u32 pc; uae_u8 *pc_p, *pc_oldp
    b = rd(syms["regs"], 88)
    r = struct.unpack("<16I", b[:64])
    pc, pcp, pco = struct.unpack("<I4xQQ", b[64:88])
    gpc = (pc + pcp - pco) if pco else (pcp - ram)
    gpc &= 0xffffffff
    a6, ch = r[14], []
    for _ in range(8):
        if not a6 or a6 >= 0x10000000 or a6 & 1:
            break
        ch.append(g32(a6 + 4))
        a6 = g32(a6)
    pcs[gpc] += 1
    chains[tuple(ch)] += 1
    time.sleep(0.01)
for pc, c in pcs.most_common(15):
    print("%08x %d" % (pc, c))
print("-- a6 chains")
for ch, c in chains.most_common(5):
    print(c, " ".join("%08x" % x for x in ch))
