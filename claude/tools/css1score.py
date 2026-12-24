#!/usr/bin/env python3
"""Score NetScorch's CSS parser and cascade against Chrome, with no emulator.

Usage: css1score.py SUITE_DIR CSSHOST [-v] [PAGE ...]

SUITE_DIR is the css1 folder of the CSS1 test suite, CSSHOST the program
built from claude/hosttest. Needs google-chrome.

For each page Chrome records every element's computed CSS1 properties. The
page's style sheets and style attributes are then replaced by what csshost
says NetScorch's cascade gives each element, and Chrome records them again.
A difference means NetScorch read or cascaded something differently.

Not checked: layout, drawing, the HTML parser, :first-line, :first-letter,
media lists, and anything layout does with a value afterwards.
"""
import collections
import glob
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.parse

PROPS = """font-family font-style font-variant-caps font-weight font-size
line-height color background-color background-image background-repeat
background-attachment background-position-x background-position-y
word-spacing letter-spacing text-decoration-line vertical-align
text-transform text-align text-indent
margin-top margin-right margin-bottom margin-left
padding-top padding-right padding-bottom padding-left
border-top-width border-right-width border-bottom-width border-left-width
border-top-style border-right-style border-bottom-style border-left-style
border-top-color border-right-color border-bottom-color border-left-color
width height float clear display white-space
list-style-type list-style-position list-style-image""".split()

# NetScorch's key names that aren't the CSS name in camel case
RENAME = {"align": "float"}
LEGACY = {"borderStyle", "borderColor"}

# Chrome is right for today's CSS but not for CSS1, which NetScorch follows
CHROME_NEWER = {
    ("sec541.htm", "word-spacing"),      # a percentage is invalid in CSS1
    ("sec542.htm", "letter-spacing"),    # likewise
    ("sec71.htm", "background-color"),   # so is 'inherit'
}

# Runs in the page. 'apply' is null for the first pass.
SCRIPT = """
const PROPS = %s, apply = %s;
const all = [document.documentElement,
  ...[...document.querySelectorAll('html *')].filter(e =>
    !e.closest('head') && e.id !== 'css1score-out' && e.id !== 'css1score')];
const isSheet = e => e.tagName === 'STYLE' ||
  (e.tagName === 'LINK' && e.relList.contains('stylesheet'));
const out = {};
if (!apply) {
  out.sheets = [...document.querySelectorAll('style,link')].filter(e =>
      isSheet(e) && !e.relList?.contains('alternate') &&
      (!e.media || matchMedia(e.media).matches) &&
      (!e.type || e.type.toLowerCase() === 'text/css'))
    .map(e => e.tagName === 'STYLE' ? {text: e.textContent, url: location.href}
                                    : {href: e.href});
  out.tree = all.map(e => ({tag: e.tagName.toLowerCase(),
    parent: all.indexOf(e.parentElement), cls: e.getAttribute('class'),
    id: e.getAttribute('id'), style: e.getAttribute('style'),
    link: e.matches('a[href],area[href]'),
    attrs: [...e.attributes].map(a => [a.name, a.value])}));
} else {
  document.querySelectorAll('style,link').forEach(e => isSheet(e) && e.remove());
  all.forEach((e, i) => {
    e.removeAttribute('style');
    for (const [k, v] of apply[i]) e.style.setProperty(k, v);
  });
}
out.styles = all.map(e => { const m = e.computedStyleMap();
  return PROPS.map(p => String(m.get(p))); });
const pre = document.createElement('pre');
pre.id = 'css1score-out';
pre.textContent = encodeURIComponent(JSON.stringify(out));
document.documentElement.appendChild(pre);
"""


def chrome(workdir, page, source, apply):
    path = os.path.join(workdir, page)
    js = SCRIPT % (json.dumps(PROPS), json.dumps(apply).replace("</", "<\\/"))
    with open(path, "wb") as f:
        f.write(source + b'\n<script id="css1score">' + js.encode() + b"</script>")
    dom = subprocess.run(
        ["google-chrome", "--headless=new", "--no-sandbox", "--disable-gpu",
         "--window-size=640,480", "--user-data-dir=" + workdir + "/.profile",
         "--host-resolver-rules=MAP * ~NOTFOUND", "--dump-dom", "file://" + path],
        capture_output=True, text=True, timeout=60, check=True).stdout
    m = re.search(r'<pre id="css1score-out">(.*?)</pre>', dom, re.S)
    if not m:
        raise RuntimeError("no result from Chrome for " + page)
    return json.loads(urllib.parse.unquote(html.unescape(m.group(1))))


def read_url(url):
    path = urllib.parse.unquote(urllib.parse.urlparse(url).path)
    try:
        with open(path, encoding="latin-1") as f:
            return f.read()
    except OSError:
        return None


def block(command, text):
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    # a line of the sheet must not end the block early
    lines = [" " + l if l.startswith("@end") else l for l in lines]
    return "\n".join([command, *lines, "@end"]) + "\n"


def imports(url, text, seen):
    """@file blocks for everything text imports, directly or not."""
    out = ""
    for m in re.finditer(r'@import\s+(?:url\(\s*)?["\']?([^"\')\s;]+)', text):
        child = urllib.parse.urljoin(url, m.group(1))
        body = read_url(child)
        if child not in seen and body is not None:
            seen.add(child)
            out += block("@file " + child, body) + imports(child, body, seen)
    return out


def script_for(page):
    out, seen = "@media 640 480\n", set()
    for s in page["sheets"]:
        url = s.get("url") or s["href"]
        text = s["text"] if "text" in s else read_url(url)
        if text is not None:
            out += imports(url, text, seen)
            out += "@base %s\n" % url + block("@sheet", text)
    stack = []
    for i, e in enumerate(page["tree"]):
        while stack and stack[-1] != e["parent"]:
            stack.pop()
            out += "-\n"
        stack.append(i)
        line = "+ " + e["tag"]
        for name, value in e["attrs"]:
            value = " ".join(value.split())
            if name != "style" and not re.search(r"[\]{}.#']", name + value):
                line += " [%s=%s]" % (name, value)
        if e["cls"]:
            line += " .'%s'" % " ".join(e["cls"].split())
        if e["id"]:
            line += " #" + e["id"]
        if e["link"]:
            line += " :link"
        if e["style"] is not None:
            line += " {%s}" % " ".join(e["style"].split())
        out += "# element %d\n%s\n" % (i, line)
    return out


def css_value(key, value):
    if key == "fontFamily":
        generic = {"serif", "sans-serif", "monospace", "cursive", "fantasy"}
        return ",".join(n if n.lower() in generic else json.dumps(n)
                        for n in value.split(","))
    return re.sub(r"url\((.*)\)", lambda m: "url(%s)" % json.dumps(m.group(1)), value)


def netscorch(csshost, page, keys):
    run = subprocess.run([csshost], input=script_for(page).encode("latin-1", "replace"),
                         capture_output=True, timeout=30, check=True)
    lines = run.stdout.decode("latin-1").split("\n")
    split = re.compile(r" (%s)=" % "|".join(keys))
    result = [None] * len(page["tree"])
    for n, line in enumerate(lines):
        if line.startswith("# element "):
            parts = split.split(lines[n + 1])
            decls = []
            for key, value in zip(parts[1::2], parts[2::2]):
                if key not in LEGACY:
                    name = RENAME.get(key, re.sub("[A-Z]", lambda m: "-" + m[0].lower(), key))
                    decls.append((name, css_value(key, value)))
            result[int(line.split()[2])] = decls
    if None in result:
        raise RuntimeError("csshost skipped an element")
    return result


def key_names():
    src = os.path.join(os.path.dirname(__file__), "../../lib/libstyle/css1prop.c")
    with open(src, encoding="latin-1") as f:
        table = re.search(r"all_keys\[\] = \{(.*?)NULL", f.read(), re.S).group(1)
    return re.findall(r'"(\w+)"', table) + list(LEGACY)


def main():
    args = [a for a in sys.argv[1:] if a != "-v"]
    verbose = "-v" in sys.argv
    if len(args) < 2:
        sys.exit(__doc__)
    suite, csshost = os.path.abspath(args[0]), os.path.abspath(args[1])
    keys = key_names()
    pages = args[2:]
    if not pages:
        # test pages have their own styles; the menu pages only link base.css
        for path in sorted(glob.glob(os.path.join(suite, "sec*.htm"))):
            with open(path, "rb") as f:
                if re.search(rb"<style|\sstyle=", f.read(), re.I):
                    pages.append(os.path.basename(path))
    passed, total, wrong = 0, 0, 0
    by_prop = collections.defaultdict(list)
    with tempfile.TemporaryDirectory() as tmp:
        work = os.path.join(tmp, "css1")
        shutil.copytree(suite, work)
        for name in pages:
            with open(os.path.join(suite, name), "rb") as f:
                source = f.read()
            ref = chrome(work, name, source, None)
            got = chrome(work, name, source, netscorch(csshost, ref, keys))
            bad = []
            for i, (a, b) in enumerate(zip(ref["styles"], got["styles"])):
                total += len(PROPS)
                for prop, x, y in zip(PROPS, a, b):
                    if x != y and (name, prop) not in CHROME_NEWER:
                        e = ref["tree"][i]
                        label = e["tag"] + ("." + e["cls"] if e["cls"] else "")
                        bad.append((prop, label, x, y))
            wrong += len(bad)
            passed += not bad
            print("%-16s %s" % (name, "%d differences" % len(bad) if bad else "match"))
            for prop, label, x, y in bad:
                by_prop[prop].append((name, label, x, y))
            if verbose:
                for prop, label, x, y in bad:
                    print("    %s %s: Chrome %s, NetScorch %s" % (label, prop, x, y))
    print("\n%d of %d pages match; %d of %d values differ (%.2f%% agree)"
          % (passed, len(pages), wrong, total, 100 * (1 - wrong / max(total, 1))))
    for prop, hits in sorted(by_prop.items(), key=lambda kv: -len(kv[1])):
        names = sorted({h[0] for h in hits})
        name, label, x, y = hits[0]
        print("  %-20s %4d on %2d pages; e.g. %s %s: Chrome %s, NetScorch %s"
              % (prop, len(hits), len(names), name, label, x, y))


if __name__ == "__main__":
    main()
