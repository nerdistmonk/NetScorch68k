#!/usr/bin/env python3
"""Load a list of pages in the running NetScorch and make one contact sheet.

    python3 runpages.py [-o DIR] [-t TIMEOUT] [-p POLL] URL|@FILE ...

@FILE reads one URL per line (blank lines and # comments skipped). For each
URL: ab.open_url() (waits for "Document: Done"), then a screenshot. Writes
DIR/NN.png, DIR/times.txt, and DIR/sheet.png (ImageMagick montage, 3 across,
captioned with the URL and load time) so a whole batch is reviewed with one
image view. A page that never reaches Done is marked TIMEOUT and the batch
goes on. Needs the guest running with NetScorch frontmost (see test.md).
"""
import argparse, os, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ab  # noqa: E402


def urls_from(args):
    for a in args:
        if a.startswith("@"):
            for line in open(a[1:]):
                line = line.strip()
                if line and not line.startswith("#"):
                    yield line
        else:
            yield a


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", "--out", default="/tmp/nw/run")
    ap.add_argument("-t", "--timeout", type=float, default=120)
    ap.add_argument("-p", "--poll", type=float, default=2.0)
    ap.add_argument("urls", nargs="+")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    shots, rows = [], []
    for i, url in enumerate(urls_from(a.urls)):
        t = ab.open_url(url, timeout=a.timeout, poll=a.poll)
        png = os.path.join(a.out, "%02d.png" % i)
        ab.shot(png)
        took = "TIMEOUT" if t is None else "%.1fs" % t
        rows.append("%s\t%s" % (took, url))
        print(rows[-1], flush=True)
        shots += ["-label", "%s  %s" % (took, url), png]
    open(os.path.join(a.out, "times.txt"), "w").write("\n".join(rows) + "\n")
    sheet = os.path.join(a.out, "sheet.png")
    subprocess.run(["montage", "-pointsize", "11", *shots, "-tile", "3x",
                    "-geometry", "+4+4", "-depth", "8", sheet], check=True)
    print(sheet)


if __name__ == "__main__":
    main()
