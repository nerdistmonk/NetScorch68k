#!/usr/bin/env python3
"""Compare the words NetScorch draws with Chrome's on a test suite's pages.

Usage: xhtmlcheck.py TESTS_DIR REPORT_DIR [-v]

TESTS_DIR holds the suite's *.htm pages (the W3C XHTML-Print suite's
current/tests), REPORT_DIR the layout reports layoutreport.py collected
from them. Needs google-chrome.

A page is listed when a word is drawn by one browser and not the other.
Chrome is not the judge: check each against the page's own instructions.
Not checked: layout, fonts, colours, form controls' values.
"""
import collections
import glob
import html
import json
import os
import re
import subprocess
import sys
import tempfile

# The words as shown: text-transform applied, hidden text left out.
SCRIPT = """<script>addEventListener("load", function () {
var d = document.createElement("pre"); d.id = "xhtmlcheck";
d.textContent = JSON.stringify({text: document.body.innerText,
  images: [].filter.call(document.images, function (i) {
    return i.naturalWidth; }).length});
document.documentElement.appendChild(d); });</script>"""


def chrome(page):
    with open(page, "rb") as f:
        data = f.read()
    end = data.lower().rfind(b"</body>")
    if end < 0:
        end = len(data)
    with tempfile.NamedTemporaryFile(suffix=".html",
                                     dir=os.path.dirname(page)) as t:
        # CDATA: the page is read as HTML, but stay valid if it isn't.
        t.write(data[:end] + SCRIPT.encode() + data[end:])
        t.flush()
        dom = subprocess.run(
            ["google-chrome", "--headless", "--disable-gpu", "--no-sandbox",
             "--dump-dom", "file://" + t.name],
            capture_output=True, timeout=60).stdout.decode("utf-8", "replace")
    m = re.search(r'<pre id="xhtmlcheck">(.*?)</pre>', dom, re.S)
    return json.loads(html.unescape(m.group(1))) if m else None


def words(text):
    # Compare letters and digits only: bullets, quotes and the Mac Roman
    # stand-ins for other characters differ for reasons of their own.
    return collections.Counter(re.findall(r"[A-Za-z0-9]+", text))


def netscorch(report):
    with open(report) as f:
        lines = f.read().split("\n")
    text, images, last = [], 0, None
    for line in lines:
        m = re.match(r'TEXT (-?\d+) (-?\d+) (\d+) .*?attr=\d+ "(.*)"$', line)
        if m:
            x, y, w = int(m.group(1)), int(m.group(2)), int(m.group(3))
            # Pieces of one word (a style change) touch each other.
            if last != (x, y):
                text.append(" ")
            text.append(m.group(4))
            last = (x + w, y)
        elif line.startswith("IMAGE "):
            images += 1
    return "".join(text), images


def main():
    args = [a for a in sys.argv[1:] if a != "-v"]
    if len(args) != 2:
        sys.exit(__doc__)
    verbose = "-v" in sys.argv
    pages = sorted(glob.glob(os.path.join(os.path.abspath(args[0]), "*.htm")))
    same = differ = missing = 0
    for page in pages:
        name = os.path.basename(page)
        report = os.path.join(args[1], name[:-4] + ".txt")
        if not os.path.exists(report):
            print("%s: no report" % name)
            missing += 1
            continue
        ref = chrome(page)
        if ref is None:
            print("%s: Chrome gave nothing" % name)
            missing += 1
            continue
        text, images = netscorch(report)
        ours, theirs = words(text), words(ref["text"])
        lost, extra = theirs - ours, ours - theirs
        if not lost and not extra and images == ref["images"]:
            same += 1
            continue
        differ += 1
        print("%s: %d words missing, %d extra, images %d/%d" %
              (name, sum(lost.values()), sum(extra.values()), images,
               ref["images"]))
        if verbose:
            for label, c in (("missing", lost), ("extra", extra)):
                if c:
                    print("  %s: %s" % (label, " ".join(list(c)[:25])))
    print("%d pages: %d the same, %d differ, %d not compared" %
          (len(pages), same, differ, missing))


if __name__ == "__main__":
    main()
