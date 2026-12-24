#!/usr/bin/env python3
"""Compare NetScorch's layout reports with Chrome's layout of the same pages.

Usage: layoutcheck.py SUITE_DIR REPORT.txt... [-v]

For each block of text it compares how far in it starts, the step down from
the line before and the step between its first two lines. Fonts differ, so
small differences are allowed, and only the start of each block is matched.
Chrome is given NetScorch's 14px text and the Mac's 72 units to the inch.
A difference is a lead to check against the spec, not a proven fault.
"""
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.parse

TOLERANCE = {"indent": 3, "above": 5, "pitch": 3}

SCRIPT = r"""
const PX = {in: 72, cm: 72 / 2.54, mm: 72 / 25.4, pt: 1, pc: 12};
const mac = s => s.replace(/([0-9]*\.?[0-9]+)(in|cm|mm|pt|pc)\b/gi,
  (_, n, u) => (n * PX[u.toLowerCase()]) + 'px');
document.querySelectorAll('style').forEach(s => s.textContent = mac(s.textContent));
document.querySelectorAll('[style]').forEach(e =>
  e.setAttribute('style', mac(e.getAttribute('style'))));
const base = document.createElement('style');
base.textContent = 'html{width:617px}';
document.head.prepend(base);
const lines = [], walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
let node, block = null, line = null;
while ((node = walk.nextNode())) {
  let e = node.parentElement;
  if (e.closest('script,style')) continue;
  while (getComputedStyle(e).display === 'inline') e = e.parentElement;
  for (const m of node.data.matchAll(/\S+/g)) {
    const r = document.createRange();
    r.setStart(node, m.index); r.setEnd(node, m.index + m[0].length);
    const box = r.getClientRects()[0];
    if (!box) continue;
    if (e !== block || Math.abs(box.top - line.y) > box.height / 2) {
      line = {new: e !== block, x: box.left + scrollX, y: box.top + scrollY, text: m[0]};
      block = e;
      lines.push(line);
    } else line.text += ' ' + m[0];
  }
}
const pre = document.createElement('pre');
pre.id = 'out';
pre.textContent = encodeURIComponent(JSON.stringify(lines));
document.documentElement.appendChild(pre);
"""


def chrome_lines(work, page):
    path = os.path.join(work, page)
    with open(path, "ab") as f:
        f.write(b"\n<script>" + SCRIPT.encode() + b"</script>")
    dom = subprocess.run(
        ["google-chrome", "--headless=new", "--no-sandbox", "--disable-gpu",
         "--blink-settings=defaultFontSize=14",
         "--user-data-dir=" + work + "/.profile",
         "--host-resolver-rules=MAP * ~NOTFOUND", "--dump-dom", "file://" + path],
        capture_output=True, text=True, timeout=60, check=True).stdout
    found = re.search(r'<pre id="out">(.*?)</pre>', dom, re.S)
    if not found:
        raise RuntimeError("no result from Chrome for " + page)
    return json.loads(urllib.parse.unquote(html.unescape(found.group(1))))


def report_lines(path):
    """The report's text, joined into lines, top to bottom."""
    runs = []
    with open(path, encoding="utf-8") as f:
        for m in re.finditer(r'^TEXT (-?\d+) (-?\d+) .*? "(.*)"$', f.read(), re.M):
            runs.append((int(m[2]), int(m[1]), m[3]))
    lines = []
    for y, x, text in sorted(r for r in runs if r[2].strip(" \xa0")):
        if lines and abs(y - lines[-1]["y"]) <= 4:
            lines[-1]["text"] += text
        else:
            lines.append({"x": x, "y": y, "text": text})
    return lines


def squash(text):
    return "".join(text.split()).lower()


def same_start(a, b):
    """Whether two lines begin alike, however soon either one wraps."""
    a, b = squash(a), squash(b)
    n = min(len(a), len(b), 40)
    return n > 0 and a[:n] == b[:n] and (n >= 8 or a == b)


def compare(chrome, mine):
    """Yields (text, measure, Chrome's, NetScorch's) and then the counts."""
    at, matched, blocks = 0, 0, 0
    for i, c in enumerate(chrome):
        if not c["new"]:
            continue
        blocks += 1
        j = next((j for j in range(at, len(mine))
                  if same_start(c["text"], mine[j]["text"])), None)
        if j is None:
            continue
        at, matched = j + 1, matched + 1
        m = mine[j]
        pairs = [("indent", c["x"], m["x"])]
        if i and j:
            pairs.append(("above", c["y"] - chrome[i - 1]["y"], m["y"] - mine[j - 1]["y"]))
        if i + 1 < len(chrome) and not chrome[i + 1]["new"] and j + 1 < len(mine):
            pairs.append(("pitch", chrome[i + 1]["y"] - c["y"], mine[j + 1]["y"] - m["y"]))
        for measure, a, b in pairs:
            if abs(a - b) > TOLERANCE[measure]:
                yield "y=%d %s" % (m["y"], c["text"][:40]), measure, round(a), b
    yield None, "matched", blocks, matched


def main():
    args = [a for a in sys.argv[1:] if a != "-v"]
    if len(args) < 2:
        sys.exit(__doc__)
    suite = args[0]
    with tempfile.TemporaryDirectory() as tmp:
        work = os.path.join(tmp, "suite")
        shutil.copytree(suite, work)
        for report in args[1:]:
            page = os.path.splitext(os.path.basename(report))[0] + ".htm"
            found = list(compare(chrome_lines(work, page), report_lines(report)))
            _, _, blocks, matched = found.pop()
            counts = {m: sum(1 for f in found if f[1] == m) for m in TOLERANCE}
            print("%-14s %d of %d blocks matched; differences: %s" % (
                page, matched, blocks,
                ", ".join("%s %d" % kv for kv in counts.items())))
            for text, measure, a, b in found if "-v" in sys.argv else []:
                print("    %-6s Chrome %4d NetScorch %4d  %s" % (measure, a, b, text))


if __name__ == "__main__":
    main()
