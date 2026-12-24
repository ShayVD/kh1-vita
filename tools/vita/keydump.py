#!/usr/bin/env python3
"""Dump the Vita runner's config.txt keys (#342): every key's name, its handler, the default of each variable
it sets, its usage text, and the watchdog's log formats, from host/vita/main.c and host/vita/keys/*.c.

The output does not depend on which of those files a key, its usage entry or a log line lives in (the
sections are sorted), so a dump taken before host/vita/main.c's split and one after it are byte-identical
when nothing changed but the files' layout:

    python3 tools/vita/keydump.py > before.txt      # on the commit before the split
    python3 tools/vita/keydump.py > after.txt
    cmp before.txt after.txt

It also fails (exit 1) when a key has two different handlers (the dispatcher's order would then decide which
one runs) or when an exact key would be taken by a prefix rule (`strncmp(line, ...)`), the two ways a move of
a key from one file to another could change what a config line does.  The mod menu's keys (menu.c) and
vgl_ui.c's (read before vitaGL starts) are not part of the split and not dumped.

A default is the Vita's: a value host/vita/main.c sets just before it reads config.txt wins over the variable's
initializer, and a definition in host/null/main.c (the host's own runner) is left out when the Vita has its own.
tests/host/config_profiles_test.py compares config/normal.txt and debug.txt with them (key_defaults, #502).

    --root DIR    the repo to read (default: this script's)
"""
import argparse
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


TOKEN = re.compile(r'/\*.*?(?:\*/|\Z)|//[^\n]*|"(?:\\.|[^"\\])*(?:"|\Z)|' + r"'(?:\\.|[^'\\])*(?:'|\Z)", re.S)


def strip_comments(s):
    """C comments and string literals' contents kept apart: comments removed, strings untouched."""
    return TOKEN.sub(lambda m: m.group(0) if m.group(0)[0] in "\"'" else " " if m.group(0)[1] == "*" else "", s)


def norm(s):
    """whitespace-free outside string literals (a handler's code as the compiler reads it)"""
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c == '"':
            j = i + 1
            while j < n and s[j] != '"':
                j += 2 if s[j] == "\\" else 1
            out.append(s[i:j + 1])
            i = j + 1
        elif c.isspace():
            # one space where two names would otherwise join (`extern int x`)
            k = i
            while k < n and s[k].isspace():
                k += 1
            if out and k < n and (out[-1][-1:].isalnum() or out[-1][-1:] == "_") and (s[k].isalnum() or s[k] == "_"):
                out.append(" ")
            i = k
        else:
            out.append(c)
            i += 1
    return "".join(out)


def match(s, i, o, c):
    """the index after the bracket that closes the one at s[i] (comments already stripped)"""
    d = 0
    n = len(s)
    while i < n:
        ch = s[i]
        if ch == '"' or ch == "'":
            j = i + 1
            while j < n and s[j] != ch:
                j += 2 if s[j] == "\\" else 1
            i = j + 1
            continue
        if ch == o:
            d += 1
        elif ch == c:
            d -= 1
            if d == 0:
                return i + 1
        i += 1
    raise ValueError("unbalanced %s" % o)


def statement_end(s, i):
    """the index after the statement starting at s[i]: a { } block, or up to its `;` at depth 0"""
    while s[i].isspace():
        i += 1
    if s[i] == "{":
        return match(s, i, "{", "}")
    d = 0
    while True:
        ch = s[i]
        if ch == '"' or ch == "'":
            j = i + 1
            while s[j] != ch:
                j += 2 if s[j] == "\\" else 1
            i = j + 1
            continue
        if ch in "([{":
            d += 1
        elif ch in ")]}":
            d -= 1
        elif ch == ";" and d == 0:
            return i + 1
        i += 1


KEY = re.compile(r'\bstr(n?)cmp\(\s*line\s*,\s*"([^"]*)"')
IF = re.compile(r"\bif\s*\(")


FUNC = re.compile(r"^[A-Za-z_][^;{}()]*\b([A-Za-z_]\w*)\s*\([^;{}]*\)\s*\{", re.M)


_starts = {}


def function_at(code, i):
    """the name of the file-scope function the index i is in"""
    k = id(code)
    if k not in _starts:
        _starts[k] = [(m.start(), m.group(1)) for m in FUNC.finditer(code)]
    name = None
    for at, nm in _starts[k]:
        if at > i:
            break
        name = nm
    return name


def handlers(code):
    """(condition, body) of every `if (...)` whose condition reads `line` against a literal, in the config
    pass (logkeep_key's own pass before the log opens is left out: it is not a config_key handler)"""
    out = []
    for m in IF.finditer(code):
        if function_at(code, m.start()) == "logkeep_key":
            continue
        p = m.end() - 1
        e = match(code, p, "(", ")")
        cond = code[p + 1:e - 1]
        if not KEY.search(cond):
            continue
        b = statement_end(code, e)
        out.append((cond, code[e:b]))
    return out


DEF = r"^(?!extern)(?:static\s+|volatile\s+|const\s+)*(?:unsigned\s+|signed\s+)?(?:u8|u16|u32|s32|int|long|char|f32|float|double|short)\b[^;(]*?\b%s\b(\s*\[[^\]]*\])?\s*(=\s*([^,;]+))?\s*[,;]"


# host/null/main.c is the host's runner, not in the Vita's build (tools/vita/build.py): its definition of a name
# host/vita defines too is the host's default, not the Vita's (kh1_host_trace: 0 there, 1 on the Vita)
HOST_ONLY = os.path.join("host", "null", "main.c")
VITA_MAIN = os.path.join("host", "vita", "main.c")
WORD = re.compile(r"[A-Za-z_]\w*")


def boot_sets(code, names):
    """name -> value for the variables host/vita/main.c sets itself just before it reads config.txt: in main() up
    to config(iso, ...) and in config() up to vpk_config_read().  They win over the definitions' initializers."""
    out = {}
    for head, call in ((r"^int main\s*\([^)]*\)\s*\{", r"\bconfig\s*\("),
                       (r"^static void config\s*\([^)]*\)\s*\{", r"\bvpk_config_read\s*\(")):
        m = re.search(head, code, re.M)
        if not m:
            continue
        body = code[m.end():match(code, m.end() - 1, "{", "}")]
        e = re.search(call, body)
        for x in re.finditer(r"(?<![\w.>*])([A-Za-z_]\w*)\s*=(?!=)\s*([^;,]+);", body[:e.start()] if e else ""):
            if x.group(1) in names:
                out[x.group(1)] = norm(x.group(2)).strip()
    return out


def defaults(root, names):
    """the Vita's default of each variable the handlers set: name -> [(file, value)], from its file-scope
    definitions, or from host/vita/main.c where that sets it before config.txt is read"""
    files = []
    for d in ("host", "src"):
        files += glob.glob(os.path.join(root, d, "**", "*.c"), recursive=True)
    res = {nm: [] for nm in names}
    boot = {}
    for f in sorted(files):
        try:
            raw = open(f, errors="replace").read()
        except OSError:
            continue
        here = names & set(WORD.findall(raw))     # most files name none of them: no need to parse those
        if not here:
            continue
        rel, t = os.path.relpath(f, root), strip_comments(raw)
        if rel == VITA_MAIN:
            boot = boot_sets(t, names)
        for nm in sorted(here & set(WORD.findall(t))):
            for m in re.compile(DEF % re.escape(nm), re.M).finditer(t):
                res[nm].append((rel, norm(m.group(3)) if m.group(3) else "(none: 0)"))
    for nm, found in res.items():
        if nm in boot:
            res[nm] = [(VITA_MAIN + ", before config.txt is read", boot[nm])]
        elif len(found) > 1:
            res[nm] = [x for x in found if x[0] != HOST_ONLY]
    return res


LHS = re.compile(r"(?<![=!<>+\-*/%&|^.>])\b([A-Za-z_]\w*)(\s*\[[^\]]*\])?\s*=(?!=)")


def entries(text):
    """the usage entries of the comment blocks: a line ` *       key=...` and its continuation lines"""
    out, cur = [], None
    for l in text.splitlines():
        if re.match(r"^ \*       \S", l) and "=" in l.split()[1]:
            if cur:
                out.append("\n".join(cur))
            cur = [l]
        elif cur is not None and re.match(r"^ \*                             \S", l):
            cur.append(l)
        else:
            if cur:
                out.append("\n".join(cur))
            cur = None
    if cur:
        out.append("\n".join(cur))
    return out


LOCAL = re.compile(r"(?:^|[;{}])(?:static\s+)?(?:const\s+)?(?:int|u32|u8|f32|char|long|s32)\b([^;]*);")


def assigned(h):
    """the names a handler assigns, less its own locals (`int n = ...`, `static char g[32]`)"""
    h = re.sub(r'"(\\.|[^"\\])*"', '""', h)
    local = set()
    for m in LOCAL.finditer(h):
        for part in re.sub(r"\([^)]*\)|\[[^\]]*\]", "", m.group(1)).split(","):
            w = re.match(r"\W*([A-Za-z_]\w*)", part.split("=")[0])
            if w:
                local.add(w.group(1))
    return set(m.group(1) for m in LHS.finditer(h)) - local


VLOG = re.compile(r"\bvlog\s*\(")


def log_formats(code):
    """every vlog() call's format string (its literals joined)"""
    out = []
    for m in VLOG.finditer(code):
        p = m.end() - 1
        e = match(code, p, "(", ")")
        args = code[p + 1:e - 1]
        lits = []
        i = 0
        while i < len(args):
            ch = args[i]
            if ch.isspace():
                i += 1
                continue
            if ch != '"':
                break
            j = i + 1
            while args[j] != '"':
                j += 2 if args[j] == "\\" else 1
            lits.append(args[i + 1:j])
            i = j + 1
        out.append("".join(lits) if lits else "(no literal) " + norm(args))
    return out


def key_files(root):
    return [os.path.join(root, VITA_MAIN)] + sorted(glob.glob(os.path.join(root, "host", "vita", "keys", "*.c")))


def key_defaults(root, keys):
    """for each config.txt key asked for: (its handlers' bodies, {variable: [(file, default)]}).  Reads the mod menu's
    keys too (menu.c, whose handlers compare `k`), and only the files that name the variables, so it takes a second
    or two.  A key with no handler gets ([], {})."""
    bodies = {k: [] for k in keys}
    for f in key_files(root) + [os.path.join(root, "host", "vita", "menu.c")]:
        code = strip_comments(open(f, errors="replace").read())
        if f.endswith("menu.c"):
            code = re.sub(r"\bstrcmp\(\s*k\s*,", "strcmp(line,", code)
        for cond, body in handlers(code):
            for m in KEY.finditer(cond):
                if not m.group(1) and m.group(2) in bodies and norm(body) not in bodies[m.group(2)]:
                    bodies[m.group(2)].append(norm(body))
    names = {k: set().union(*map(assigned, b)) - {"line"} for k, b in bodies.items()}
    found = defaults(root, set().union(*names.values()))
    return {k: (bodies[k], {nm: found[nm] for nm in names[k]}) for k in keys}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=HERE)
    a = ap.parse_args()
    files = key_files(a.root)
    raw = {f: open(f, errors="replace").read() for f in files}
    code = {f: strip_comments(t) for f, t in raw.items()}
    bad = []
    keys = {}       # key -> set of normalized handlers
    prefixes = []   # (prefix, handler)
    for f in files:
        for cond, body in handlers(code[f]):
            h = "if (%s) %s" % (norm(cond), norm(body))
            for m in KEY.finditer(cond):
                if m.group(1):
                    prefixes.append((m.group(2), h))
                else:
                    keys.setdefault(m.group(2), set()).add(h)
    print("# keys: %d names, %d prefix rules" % (len(keys), len(prefixes)))
    sets = set()
    for k in sorted(keys):
        hs = sorted(keys[k])
        if len(hs) > 1:
            bad.append("key %s has %d different handlers" % (k, len(hs)))
        for h in hs:
            print("key %s: %s" % (k, h))
            sets.update(assigned(h))
    for p, h in sorted(prefixes):
        print("prefix %s: %s" % (p, h))
        for k in keys:
            if k.startswith(p) and p and re.search(r"atoi\(\s*line\s*\+\s*%d\s*\)" % len(p), h):
                n = re.match(r"[+-]?\d+", k[len(p):])
                if n and re.search(r"atoi\(line\+%d\)==%d(?!\d)" % (len(p), int(n.group(0))), h):
                    bad.append("key %s would be taken by the prefix rule %s" % (k, p))
    sets.discard("line")
    print("# defaults of the variables the handlers assign (file-scope definitions under host/ and src/)")
    for nm, found in sorted(defaults(a.root, sets).items()):
        for f, val in found:
            print("default %s = %s (%s)" % (nm, val, f))
    print("# usage entries")
    for e in sorted(e for f in files for e in entries(raw[f])):
        print(e)
    print("# watchdog / log formats (vlog)")
    for fm in sorted(fm for f in files for fm in log_formats(code[f])):
        print("log " + fm)
    for b in bad:
        print("keydump: " + b, file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
