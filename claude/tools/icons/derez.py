"""Print resources from a Mac resource file as Rez `data` statements, to
bring Netscape's artwork into a NetScorch .r file unchanged.

    python3 derez.py FILE TYPE ID [ID...] > out.r

FILE is an AppleDouble (.rsrc.rsrc) or MacBinary file; a relative path is
looked up in the 1998 source drop. cmd/macfe68k/imgicons.r is
`derez.py cmd/macfe/rsrc/navigator/ArtworkRat.rsrc.rsrc cicn 317 318 319 320`
below its comment.
"""
import sys
from macrsrc import hexlines, resources

path, typ, ids = sys.argv[1], sys.argv[2], [int(i) for i in sys.argv[3:]]
R = resources(path)
out = []
for i in ids:
    name, d = R[(typ, i)]
    label = '%d, "%s"' % (i, name) if name else "%d" % i
    out.append("data '%s' (%s) {\n%s\n};\n" % (typ, label, hexlines(d, 32, "\t")))
sys.stdout.write("\n".join(out))
