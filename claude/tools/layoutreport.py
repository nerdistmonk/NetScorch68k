#!/usr/bin/env python3
"""Collect layout reports from a -DLAYOUT_REPORT=ON NetScorch in the emulator.

Usage: layoutreport.py OUTDIR URL...

NetScorch must be running with AppleBridge (claude/test.md). Saves each
page's layout.txt as OUTDIR/<page name>.txt. No screenshots.
"""
import os
import sys
import time

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import ab  # noqa: E402


def collect(url, tries=60):
    ab.open_url(url, wait=2)
    for _ in range(tries):
        try:
            text = ab.readfile("untitled:layout.txt").decode("mac_roman")
        except OSError:
            text = ""
        lines = text.replace("\r", "\n").split("\n")
        if lines[0].endswith(" " + url) and "END" in lines:
            return "\n".join(lines)
        time.sleep(1)
    raise RuntimeError("no report for " + url)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    os.makedirs(sys.argv[1], exist_ok=True)
    for url in sys.argv[2:]:
        start = time.time()
        report = collect(url)
        name = os.path.splitext(url.rsplit("/", 1)[-1])[0] + ".txt"
        with open(os.path.join(sys.argv[1], name), "w") as f:
            f.write(report)
        print("%s: %d items, %.0f s" % (name, report.count("\n") - 2, time.time() - start))


if __name__ == "__main__":
    main()
