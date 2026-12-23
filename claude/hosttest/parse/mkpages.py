#!/usr/bin/env python3
"""Writes the parsehost test pages into this directory.

nulattr.html   NUL bytes inside attribute values, before an escape.
hibyte.html    non-ASCII bytes in tag names.
comments.html  thousands of unterminated comments, each found only when the
               document ends.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))

PAGES = {
    'nulattr.html': b'<a href="x\0&amp;yyyyyyyy" name=\0&lt;zzzz title=\'\0&#65;\'>t</a>'
                    b'<body bgcolor="\0&amp;aaaaaaaa">',
    # hashes (high bit ignored) like "table", so reaches the name comparison
    'hibyte.html': b'<t\xe1ble>x</t\xe1ble>',
    'comments.html': b'<!-- ' * 3000,
}

for name, data in PAGES.items():
    with open(os.path.join(HERE, name), 'wb') as f:
        f.write(data)
