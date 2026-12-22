#!/usr/bin/env python3
"""Write lib/libi18n/sbtables.h, the legacy single-byte charsets' upper
halves, from Python's codecs:

    python3 sbtables.py > ../../lib/libi18n/sbtables.h
"""

# name, codec. The order is that of the INTL_SB_ numbers.
SETS = [
    ("CP1252", "cp1252"),
    ("CP1250", "cp1250"),
    ("LATIN2", "iso8859_2"),
    ("CP1251", "cp1251"),
    ("KOI8_R", "koi8_r"),
    ("KOI8_U", "koi8_u"),
    ("8859_5", "iso8859_5"),
    ("CP866", "cp866"),
    ("CP1253", "cp1253"),
    ("8859_7", "iso8859_7"),
    ("CP1254", "cp1254"),
    ("CP1257", "cp1257"),
    ("8859_4", "iso8859_4"),
]


def ucs(codec, byte):
    try:
        return ord(bytes([byte]).decode(codec))
    except UnicodeDecodeError:
        # WHATWG: windows-125x's undefined C1 bytes are the controls
        return byte if byte < 0xA0 else 0xFFFD


print("/* Made by claude/tools/sbtables.py: bytes 0x80-0xFF as Unicode. */")
for i, (name, _) in enumerate(SETS):
    print("#define INTL_SB_%s %d" % (name, i))
print("#define INTL_SB_COUNT %d" % len(SETS))
print("\n#ifdef INTL_SB_TABLES")
print("static const unsigned short sb_high[INTL_SB_COUNT][128] = {")
for name, codec in SETS:
    print("\t{\t/* %s */" % name)
    for row in range(0x80, 0x100, 8):
        print("\t\t" + " ".join("0x%04X," % ucs(codec, b)
                                for b in range(row, row + 8)))
    print("\t},")
print("};")
print("#endif")
