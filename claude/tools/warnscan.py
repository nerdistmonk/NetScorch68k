"""Compile Mac build sources again with warnings on.

The Mac build passes -w to the 1998 code, so a clean build proves nothing
about warnings. This reruns the compile line CMake wrote for each matching
source (its target's flags and any per-file flags such as stubctxt.c's
-include), drops -w, adds the given flags, and prints the warnings.

Run from the repo after `make -C build`:
    python3 claude/tools/warnscan.py 'cmd/stubfe/.*\\.c' -Wreturn-type
    python3 claude/tools/warnscan.py 'cmd/macfe68k/.*\\.c' -Wall -Wextra
The first argument is a regex matched against repo-relative source paths.
"""
import glob, os, re, shlex, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
pat, extra = re.compile(sys.argv[1]), sys.argv[2:]
seen = set()
for bm in sorted(glob.glob(os.path.join(ROOT, "build/CMakeFiles/*/build.make"))):
    fm = bm.replace("build.make", "flags.make")
    if not os.path.exists(fm):
        continue
    flags = {}
    for l in open(fm):
        m = re.match(r"(C_\w+) = (.*)", l)
        if m:
            # CMake escapes '#' as '\#' inside quoted defines.
            flags[m.group(1)] = [x.replace("\\#", "#") for x in shlex.split(m.group(2))]
    for l in open(bm):
        m = re.match(r"\t(\S+gcc) \$\(C_DEFINES\) \$\(C_INCLUDES\) \$\(C_FLAGS\)(.*?) -MD .* -c (\S+\.c)$", l)
        if not m:
            continue
        gcc, perfile, src = m.groups()
        rel = os.path.relpath(src, ROOT)
        if rel in seen or not pat.fullmatch(rel):
            continue
        seen.add(rel)
        args = (flags.get("C_DEFINES", []) + flags.get("C_INCLUDES", [])
                + [x for x in flags.get("C_FLAGS", []) if x != "-w"]
                + shlex.split(perfile) + extra)
        r = subprocess.run([gcc] + args + ["-o", os.devnull, "-c", src],
                           capture_output=True, text=True, cwd=os.path.dirname(bm))
        for e in r.stderr.splitlines():
            if "warning" in e or "error" in e:
                print(e.replace(ROOT + "/", ""))
print("%d files" % len(seen), file=sys.stderr)
