#!/usr/bin/env python3
"""config/normal.txt and config/debug.txt against the build's defaults (#502, run by make test).

A profile line that repeats today's default goes stale without a sign when the default moves: both profiles kept
an old vu0rnat= for a month, so everyone who copied one ran without two later optimisations (#500).  So a line must
equal the default (tools/vita/keydump.py key_defaults, read from the source), or be in ALLOWED with its reason.  An
ALLOWED entry that no longer differs from the default fails too: remove it.

It also checks host/vita/main.c's config_defs (the boot log's `config:` line): a row's variable must be the one the
key's handler sets.

    python3 tests/host/config_profiles_test.py [--root DIR]
"""
import argparse
import os
import re
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(HERE, "tools", "vita"))
import keydump  # noqa: E402

# (profile, key): (the profile's value, why it is not the default)
ALLOWED = {
    ("normal.txt", "fps"): ("1", "the profiles show the FPS counter (docs/DEBUG.md)"),
    ("debug.txt", "fps"): ("1", "the profiles show the FPS counter (docs/DEBUG.md)"),
    ("normal.txt", "natvb"): ("1", "every cached vertex word hashed, not a sample (docs/PERFORMANCE.md, item 2)"),
    ("debug.txt", "natvb"): ("1", "every cached vertex word hashed, not a sample (docs/PERFORMANCE.md, item 2)"),
    ("debug.txt", "gputime"): ("1", "the debug profile's GPU times by scene (docs/DEBUG.md)"),
    ("debug.txt", "shaderlog"): ("1", "the debug profile's shader cache and compile times (docs/DEBUG.md)"),
}
# keys whose handler calls a setter: the variable behind it
SETTER = {"natjcsplit": "jc_split"}
# text keys: main() fills the default in with snprintf(NAME, sizeof NAME, "%s/FILE", kh1_vita_dir)
PATHS = {"iso": "iso", "mc": "mc_dir"}


def atoi(v):
    m = re.match(r"\s*[+-]?\d+", v)
    return int(m.group(0)) if m else 0


def number(v):
    """a C integer constant (keydump's "(none: 0)" is an uninitialised variable), or None"""
    if v == "(none: 0)":
        return 0
    m = re.fullmatch(r"([+-]?)(0[xX][0-9a-fA-F]+|\d+)[uUlL]*", v)
    if not m:
        return None
    d = m.group(2)
    n = int(d, 16) if d[:2] in ("0x", "0X") else int(d, 8) if d[0] == "0" else int(d)
    return -n if m.group(1) == "-" else n


def stored(body, v):
    """the number the handler makes of the text v (it reads hex only with strtol / strtoul)"""
    m = re.search(r'strcmp\(v,"([^"]*)"\)==0;', body)
    if m:
        return int(v == m.group(1))
    if re.search(r"strtou?l\(v,(?:0|NULL|&\w+),0\)", body):
        return number(v)
    n = atoi(v)
    return int(n != 0) if re.search(r"atoi\(v\)!=0", body) else n


def path_default(main_c, name):
    d = re.search(r'\bkh1_vita_dir\[\]\s*=\s*"([^"]*)"', main_c)
    m = re.search(r'snprintf\(\s*%s\s*,\s*sizeof %s\s*,\s*"%%s/([^"]*)"\s*,\s*kh1_vita_dir\s*\)' % (name, name), main_c)
    return "%s/%s" % (d.group(1), m.group(1)) if d and m else None


def profile_lines(path):
    """(line number, key, value) as vpk_config_read takes them"""
    out = []
    for n, l in enumerate(open(path), 1):
        if l.startswith("#") or "=" not in l:
            continue
        k, v = l.split("=", 1)
        out.append((n, k, v.rstrip("\r\n ")))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=HERE)
    root = ap.parse_args().root
    bad = []
    main_c = keydump.strip_comments(open(os.path.join(root, keydump.VITA_MAIN), errors="replace").read())
    profiles = {p: profile_lines(os.path.join(root, "config", p)) for p in ("normal.txt", "debug.txt")}
    rows = re.findall(r'\bCD\(\s*"(\w+)"\s*,\s*(\w+)\s*,', main_c)
    if not rows:
        bad.append("host/vita/main.c: no config_defs rows found (the check reads its CD(\"key\", variable, ...) lines)")
    keys = {k for ls in profiles.values() for _, k, _ in ls} | {k for k, _ in rows}
    info = keydump.key_defaults(root, keys)
    setters = keydump.defaults(root, set(SETTER.values()))

    def default(k):
        """(the default as text, what it is compared as), or an error text"""
        bodies, found = info[k]
        if not bodies:
            return None, "no handler takes this key"
        if len(bodies) > 1:
            return None, "%d different handlers" % len(bodies)
        if k in SETTER:
            found = {SETTER[k]: setters[SETTER[k]]}
        if len(found) != 1:
            return None, "its handler sets %s, not one variable" % (", ".join(sorted(found)) or "none")
        vals = {number(v) for _, v in next(iter(found.values()))}
        if len(vals) != 1 or None in vals:
            return None, "no single number as its default: %s" % found
        return vals.pop(), None

    differ = set()
    for p, ls in profiles.items():
        seen = set()
        for n, k, v in ls:
            at = "config/%s:%d: %s=%s" % (p, n, k, v)
            if k in seen:
                bad.append("%s: the key is there twice" % at)
            seen.add(k)
            if k in PATHS:
                want, have = path_default(main_c, PATHS[k]), v
                err = None if want else "no default path found in host/vita/main.c"
            else:
                want, err = default(k)
                have = stored(info[k][0][0], v) if not err else None
            if err:
                bad.append("%s: %s" % (at, err))
                continue
            if have == want:
                continue
            differ.add((p, k))
            shown = "%d (0x%x)" % (want, want) if isinstance(want, int) and want > 9 else want
            if (p, k) not in ALLOWED:
                bad.append("%s: the default is %s. Remove the line, or give the reason in ALLOWED "
                           "(tests/host/config_profiles_test.py)" % (at, shown))
            elif ALLOWED[p, k][0] != v:
                bad.append("%s: ALLOWED has the value %s, the default is %s" % (at, ALLOWED[p, k][0], shown))
    for p, k in sorted(set(ALLOWED) - differ):
        bad.append("ALLOWED has %s's %s, which the profile no longer sets to something else than the default: "
                   "remove the entry" % (p, k))
    for k, var in rows:
        if var not in info[k][1]:
            bad.append("host/vita/main.c: config_defs has %s with %s, but its handler sets %s" %
                       (k, var, ", ".join(sorted(info[k][1])) or "nothing found"))
    for b in bad:
        print("config_profiles_test: " + b, file=sys.stderr)
    if bad:
        return 1
    print("config_profiles_test: %d + %d profile lines, %d deliberate differences, %d boot log keys: PASS" %
          (len(profiles["normal.txt"]), len(profiles["debug.txt"]), len(differ), len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
