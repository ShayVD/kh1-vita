#!/usr/bin/env python3
"""The game's C must not leave a non-void function's return value undefined (2026-11-16, triage ticket 2).

On the EE a bare `return;` or a fall off the end of a non-void function hands back whatever the last call left in
v0, and the PS2 objects still match.  On ARM it is undefined: GCC 15 compiled gamedata.c's func_001ee698 (an item's
name, `return;` after the name lookup) as `movs r0, #0`, and the 0.8.0 run crashed in the Moogle's synthesis menu on
the NULL name (docs/vita-run-2026-11-16.md).  The build's `-w` hid gcc's two diagnostics for it:

    no-value   'return' with no value, in function returning non-void   (-Wreturn-mismatch; -Wreturn-type before gcc 14)
    falls-off  control reaches end of non-void function                  (-Wreturn-type)

tools/vita/build.py compiles the game files without `-w` and with those two warnings on, reads them from the
compiler's output and fails the build on any hit tools/vita/return_allow.tsv does not list (path, function, kind,
and the reason the value is never read).  A listed row nothing hits any more is printed as stale, not failed.

    python3 -I tools/vita/returncheck.py              # the same check without a build: every game file compiled
                                                      # with the Vita's gcc to /dev/null (a few minutes)
    python3 -I tools/vita/returncheck.py --cc GCC     # another gcc (any target; the flags are the Vita build's)
    python3 -I tools/vita/returncheck.py --stderr F   # judge a compiler output already written to F
    python3 -I tools/vita/returncheck.py --lint       # each allow-list row names a function its file defines

Exit 1 when a hit is not listed.
"""
import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ALLOW = os.path.join(ROOT, "tools", "vita", "return_allow.tsv")

KINDS = (
    ("no-value", re.compile(r"'return' with no value, in function returning non-void|"
                            "‘return’ with no value, in function returning non-void")),
    ("falls-off", re.compile(r"control reaches end of non-void function")),
)
IN_FUNC = re.compile(r"^(.*?): In function ['‘]([^'’]+)['’]:")
WARN = re.compile(r"^(.*?):(\d+):(?:\d+:)? (?:warning|error): (.*)$")


def warn_flags(gcc_major):
    """The flags that turn both diagnostics on (gcc 14 split -Wreturn-mismatch from -Wreturn-type)."""
    return ["-Wreturn-type"] + (["-Wreturn-mismatch", "-Wno-error=return-mismatch"] if gcc_major >= 14 else [])


def without_w(flags):
    """A flag list without -w, which would silence the two diagnostics."""
    return [f for f in flags if f != "-w"]


def norm(path):
    """A compiler-printed path as the allow-list writes it: relative to the repo, decomp/src as src."""
    p = os.path.relpath(os.path.join(ROOT, path) if not os.path.isabs(path) else path, ROOT)
    if p.startswith("decomp" + os.sep + "src" + os.sep):
        p = p[len("decomp" + os.sep):]
    return p.replace(os.sep, "/")


def hits(stderr):
    """[(path, function, kind, line)] for each diagnostic of the two kinds in a gcc output."""
    out = []
    func = {}
    for l in stderr.splitlines():
        m = IN_FUNC.match(l)
        if m:
            func[norm(m.group(1))] = m.group(2)
            continue
        m = WARN.match(l)
        if not m:
            continue
        for kind, rx in KINDS:
            if rx.search(m.group(3)):
                p = norm(m.group(1))
                out.append((p, func.get(p, "?"), kind, int(m.group(2))))
                break
    return out


def load_allow(path=ALLOW):
    """{(path, function, kind): reason} from the allow-list (TAB-separated, # comments)."""
    allow = {}
    for n, l in enumerate(open(path), 1):
        if not l.strip() or l.startswith("#"):
            continue
        f = l.rstrip("\n").split("\t")
        if len(f) < 4 or f[2] not in dict(KINDS) or not f[3].strip():
            raise SystemExit("returncheck: %s:%d: want PATH, FUNCTION, KIND (no-value / falls-off), REASON" % (path, n))
        allow[(f[0], f[1], f[2])] = f[3]
    return allow


def judge(found, allow, log=print, who="returncheck"):
    """Print the verdict; 1 when a hit is not in the allow-list."""
    found = sorted(set(found))
    keys = set((p, fn, k) for p, fn, k, _ in found)
    new = [h for h in found if (h[0], h[1], h[2]) not in allow]
    stale = sorted(k for k in allow if k not in keys)
    for p, fn, k in stale:
        log("%s: stale allow-list row (nothing hits it any more; delete it): %s %s %s" % (who, p, fn, k))
    for p, fn, k, line in new:
        log("%s: %s:%d: %s: %s" % (who, p, line, fn, "a bare `return;` in a non-void function" if k == "no-value"
                                   else "falls off the end of a non-void function"))
    if new:
        log("%s: %d function(s) leave their return value undefined on ARM (the EE's v0 is not kept): return the value "
            "the EE returns, or, when no caller reads it, list it with the reason in tools/vita/return_allow.tsv"
            % (who, len(new)))
        return 1
    log("%s: %d hit(s), all listed in tools/vita/return_allow.tsv" % (who, len(found)))
    return 0


def lint(allow):
    """1 when an allow-list row's file does not define its function (a typo, or a function moved)."""
    bad = 0
    for p, fn, k in sorted(allow):
        path = os.path.join(ROOT, p)
        text = open(path, errors="replace").read() if os.path.isfile(path) else ""
        if not re.search(r"^[A-Za-z_][\w \t*]*\b%s\s*\([^;]*\{" % re.escape(fn), text, re.M):
            print("returncheck: allow-list row %s %s %s: the file does not define the function" % (p, fn, k))
            bad = 1
    if not bad:
        print("returncheck: %d allow-list rows name functions their files define" % len(allow))
    return bad


def compile_all(cc, jobs):
    """Every game file (and draft) compiled as the Vita build does, to /dev/null; the hits."""
    sys.path.insert(0, os.path.join(ROOT, "tools", "host"))
    sys.path.insert(0, os.path.join(ROOT, "tools", "vita"))
    import build  # noqa: E402
    import census  # noqa: E402
    major = build.gcc_major(cc)
    flags = without_w(build.CFLAGS) + build.OPTS[build.DEFAULT_OPT][0] + build.TARGETS["vita"]["defines"] + \
        (build.CFLAGS_GCC14 if major >= 14 else []) + warn_flags(major)
    files = census.game_files() + census.draft_files()

    def one(path):
        p = subprocess.run([cc] + flags + census.game_flags(path) + build.UNIT_INC.get(path, []) +
                           ["-S", "-o", os.devnull, path], cwd=ROOT, capture_output=True, text=True,
                           env=dict(os.environ, LC_ALL="C"))
        return path, p.returncode, p.stderr
    found, bad = [], []
    with ThreadPoolExecutor(jobs) as ex:
        for path, rc, err in ex.map(one, files):
            found += hits(err)
            if rc:
                bad.append((path, (census.first_error(err) or [err.strip()[-300:]])[0]))
    for path, e in bad:
        print("returncheck: %s does not compile: %s" % (path, e))
    print("returncheck: %d files compiled with %s" % (len(files), os.path.basename(cc)))
    return found, bool(bad)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cc", default=os.path.join(os.environ.get("VITASDK", "/usr/local/vitasdk"), "bin",
                                                 "arm-vita-eabi-gcc"))
    ap.add_argument("--stderr", help="judge this file of compiler output instead of compiling")
    ap.add_argument("--allow", default=ALLOW)
    ap.add_argument("--lint", action="store_true", help="check the allow-list's rows against the C only")
    ap.add_argument("-j", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    allow = load_allow(a.allow)
    if a.lint:
        return lint(allow)
    if a.stderr:
        return judge(hits(open(a.stderr, errors="replace").read()), allow)
    found, bad = compile_all(a.cc, a.j)
    return judge(found, allow) or int(bad)


if __name__ == "__main__":
    sys.exit(main())
