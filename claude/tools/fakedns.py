"""Fake DNS on 127.0.0.1:5353 for the DNS test rig (plan.md, Testing).
Answers by name: *nx.test NXDOMAIN; frogfind.net, nodata.test NODATA;
names containing servfail, refused, trunc, cname or drop get that
answer; anything else A 127.0.0.1. usage: fakedns.py"""
import socket, struct, sys
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 5353))
while True:
    q, a = s.recvfrom(512)
    tid, flags = struct.unpack(">HH", q[:4])
    i, labels = 12, []
    while q[i]:
        labels.append(q[i+1:i+1+q[i]].decode()); i += q[i] + 1
    name = ".".join(labels).lower(); qend = i + 5
    qtype = struct.unpack(">H", q[i+1:i+3])[0]
    rcode, ans, extra = 0, b"", 0
    if "drop" in name:
        print(name, "dropped", flush=True); continue
    if "servfail" in name:
        rcode = 2
    elif "refused" in name:
        rcode = 5
    elif "trunc" in name:
        extra = 0x0200
    elif "cname" in name:
        tgt = b"\x07nowhere\x04test\x00"
        ans = b"\xc0\x0c" + struct.pack(">HHIH", 5, 1, 60, len(tgt)) + tgt
    elif name.endswith("nx.test"):
        rcode = 3
    elif name.endswith("frogfind.net") or name.endswith("nodata.test"):
        pass
    else:
        if qtype == 1:
            ans = b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 60, 4) + socket.inet_aton("127.0.0.1")
    hdr = struct.pack(">HHHHHH", tid, 0x8180 | rcode | extra, 1, 1 if ans else 0, 0, 0)
    s.sendto(hdr + q[12:qend] + ans, a)
    print(name, qtype, "rcode", rcode, "answers", 1 if ans else 0, flush=True)
