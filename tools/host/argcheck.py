#!/usr/bin/env python3
"""Find the calls that work on the EE only because of its registers (phase 5,
docs/vita-port-plan.md section 5.1b "Register passthrough").

m2c and the matching drafts sometimes leave a call with fewer arguments than
the callee takes, through an unprototyped declaration (`T f();`) or cast
(`#define f ((T (*)()) f)`): on the EE the caller's own a0-a3 are still in the
registers, so the callee reads the right values; on x86 or ARM it reads
garbage. The same for a function defined `void` whose callers use its value
(v0 still holds the last call's result on the EE). Both are wrong C that the
PS2 build cannot see, so this reads the source:

    python3 -I tools/host/argcheck.py [--tsv out/host/argcheck.tsv]

lists (file, line, callee, args passed, params defined) for calls with fewer
arguments than the definition in src/ (or a draft of shift/drafts.tsv), and the
calls of void-defined functions whose value is used (assigned, returned,
compared, passed on), and the void functions handed to the task lists as tasks
(`task` rows: func_0011f090's callback, or a wrapper's that passes its own
parameter on, like func_0011ef10): func_0011f130 drops a task whose value has
bit 2 set, so a void one is removed or kept by whatever x86 / ARM leaves in the
return register (session 138's func_00133a88).
Variadic definitions and `(void)` are understood; K&R definitions count their
identifier list. A heuristic over the text: check each hit by hand.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

DEF_RX = re.compile(r"^(?!\s)(?:static\s+)?(?:const\s+)?(KH1_V0\(\w+\)\s*|[A-Za-z_][\w \t\*]*?)\b(func_[0-9a-f]{8}|[A-Za-z_]\w*)\s*\(([^;{)]*)\)\s*(?:\{|$)", re.M)
CALL_RX = re.compile(r"\b(func_[0-9a-f]{8})\s*\(")

# Hits read by hand and left as they are (file, callee): the reason.
BENIGN = {
    # the summons and xl_limit (2026-11-06, --ovl)
    ("ovl/xl_limit/auto/text_00f20000_3.c", "func_00f20208"):
        "func_00f211b0 / func_00f21620 return it, but they are a class's 2nd callback (func_0014f830), which "
        "every class defines void (class15.c func_0014c428): nobody reads the value",
    ("ovl/xs_dumbo/auto/text_00f20000_3.c", "func_00f20238"):
        "on the EE a0 is the 1 func_00130340 leaves; func_00f20238 hands it to func_0014a408, which never reads it",
    ("ovl/xs_genie/auto/text_00f20000.c", "func_0012ccb0"):
        "func_00f20480 is the command menu's callback D_00524F74, called as void (cmdmenu.nostrict.c)",
    # wm.x (session 142, --ovl wm)
    ("nonmatchings/session141/wm/func_00f6cfa0.c", "func_0011d768"):
        "comma expressions in the draft's loop condition: their value is the 1 / 0 after the call",
    ("nonmatchings/session141/wm/func_00f43430.c", "func_00f41c28"):
        "func_00f41c28 ends in a task loop and never returns",
    ("ovl/wm/auto/text_00f40000.c", "func_00f44078"):
        "a tail-call wrapper's `return`; nothing reads the wrapper's value",
    ("ovl/wm/auto/text_00f40000_1.c", "func_00f43fd8"):
        "a tail-call wrapper's `return`; nothing reads the wrapper's value",
    ("ovl/wm/auto/text_00f60000.c", "func_001f3c20"):
        "a tail-call wrapper's `return`; nothing reads the wrapper's value",
    ("ovl/wm/hand/func_00f37770.nosib.c", "func_001bf098"):
        "a statement in a switch case (the text heuristic reads it as a value)",
    # gb.x (session 145, --ovl gb)
    ("nonmatchings/session141/gb/func_00f45ea8.c", "func_0011d768"):
        "comma expressions in the draft's loop condition: their value is the 1 / 0 after the call",
    ("ovl/gb/auto/text_00f40000.c", "func_001f3c20"):
        "a tail-call wrapper's `return`; nothing reads the wrapper's value",
    ("ovl/gb/hand/func_00f40438.c", "func_00f3e388"):
        "the missing f32 is the caller's $f12; func_00f40438 (and its twin func_00f405c0) is never called (no jal, no pointer)",
    ("nonmatchings/session141/gb/func_00f40b68.c", "func_00f40830"):
        "the missing lim / base are only read for a type above 5; func_00f40b68 passes 0-5, whose cases set both",
    ("src/game/dkmovie.c", "func_0024b138"):
        "func_00111238 names the disc / IPU calls and is never called (no jal, j or pointer to it)",
    ("src/game/dkmovie.c", "sceIpuSync"):
        "the same never-called func_00111238 (session 137, seen once named calls were checked)",
    # Value uses whose value nobody reads (session 63): the caller returns it, and
    # every caller of that caller drops it.
    ("src/menu/loadmenu.c", "func_00207bb0"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/menu/party.c", "func_00207bb0"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/menu/savemenu.c", "func_00207bb0"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/menu/choice.c", "func_00205938"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/menu/choice2.c", "func_00205938"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/menu/journal_s0.c", "func_0010edb0"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/menu/journal_s1.c", "func_0010edb0"):
        "a window callback returns it, and src/text/textwin.c calls window callbacks as void",
    ("src/game/trinity.nostrict.c", "func_00158af0"):
        "returned by func_00158b88 (plctl.nostrict.c), whose callers call it as a statement",
    ("src/obj/areabox.c", "func_00142058"):
        "returned by func_0014f1b8 (roomobj.c), whose callers call it as a statement",
    ("src/obj/roomobj.nostrict.c", "func_0013b9c8"):
        "returned by func_001323a0 (actor.nostrict.c), whose callers call it as a statement",
    ("src/obj/class1b.nostrict.c", "func_001337e0"):
        "returned by func_001519c0 (plctl.nostrict.c), whose callers call it as a statement",
    # Session 64: a key with a third name (the caller) covers that caller only.
    ("src/obj/class1a.c", "func_00130398", "func_00150bf8"):
        "returned by class 0x1A's handler at D_00350D88 +0xC, which func_0013e558 (plctl.c) calls as a statement",
    ("src/ppp/ryjkekoto.c", "func_001a1158"):
        "returned by a ppp frame callback, and pppsys.nostrict.c's dispatchers call frame callbacks as statements",
    ("src/text/winpart.c", "func_00206370", "func_002066b0"):
        "returned by func_002066b0, whose 39 main-ELF calls are all statements (recheck against the overlays, 5.2)",
}


def ovl_files(name):
    """an overlay's C (ovl/NAME/) and its drafts (ovl/NAME/drafts.tsv), for --ovl (session 142)"""
    out = []
    for d, _, fs in os.walk(os.path.join(ROOT, "ovl", name)):
        out += [os.path.relpath(os.path.join(d, f), ROOT) for f in fs if f.endswith(".c")]
    t = os.path.join(ROOT, "ovl", name, "drafts.tsv")
    if os.path.exists(t):
        for l in open(t):
            f = l.rstrip("\n").split("\t")
            if len(f) >= 2 and f[0].startswith("func_"):
                out.append(f[1])
    return sorted(out)


def files(sdk=False):
    """The game's C files and shift/drafts.tsv's drafts; with sdk, src/sdk/'s C (definitions only:
    the game calls libm's sinf as func_0026b7d0, session 135)."""
    out = []
    for d, _, fs in os.walk(os.path.join(ROOT, "src")):
        rel = os.path.relpath(d, ROOT)
        if (rel == "src/sdk" or rel.startswith("src/sdk/")) != sdk:
            continue
        out += [os.path.join(rel, f) for f in fs if f.endswith(".c")]
    if sdk:
        return sorted(out)
    for l in open(os.path.join(ROOT, "shift", "drafts.tsv")):
        f = l.rstrip("\n").split("\t")
        if len(f) >= 2 and f[0].startswith("func_"):
            out.append(f[1])
    return sorted(out)


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def nparams(p):
    p = p.strip()
    if p in ("", "void"):
        return 0, False
    parts = [x for x in p.split(",") if x.strip()]
    var = parts[-1].strip() == "..."
    return len(parts) - (1 if var else 0), var


def call_args(s, i):
    """Count the arguments of the call whose '(' is at s[i]; None if unbalanced."""
    depth, n, empty = 0, 0, True
    j = i
    while j < len(s):
        c = s[j]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return 0 if empty else n + 1
        elif c == "," and depth == 1:
            n += 1
        elif depth >= 1 and not c.isspace():
            empty = False
        j += 1
    return None


def split_args(s, i):
    """The argument texts of the call whose '(' is at s[i] (None if unbalanced)."""
    depth, out, cur = 0, [], ""
    for j in range(i, len(s)):
        c = s[j]
        if c in "([{":
            depth += 1
            if depth == 1:
                continue
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                return out + [cur.strip()] if cur.strip() or out else []
        elif c == "," and depth == 1:
            out.append(cur.strip())
            cur = ""
            continue
        cur += c
    return None


def body_end(s, i):
    """The index past the '}' that closes the '{' at or after s[i]."""
    i = s.find("{", i)
    depth = 0
    for j in range(i, len(s)):
        if s[j] == "{":
            depth += 1
        elif s[j] == "}":
            depth -= 1
            if depth == 0:
                return j + 1
    return len(s)


# The task lists' adders: callee -> the index of its task callback argument (proc.nostrict.c
# func_0011f090(list, key, fn)); wrappers that pass a parameter of theirs on are found below.
TASK_ADDERS = {"func_0011f090": 2}


def task_rows(srcs, defs, alias):
    """('task', file, line, callee, adder, 'void', definition) for void functions passed as tasks."""
    adders = dict(TASK_ADDERS)
    bodies = []  # (file, name, param names, body start, body end)
    for f, s in srcs.items():
        for m in DEF_RX.finditer(s):
            name = alias.get(m.group(2), m.group(2))
            if not name.startswith("func_") or m.group(1).strip() in ("return", "else", "if"):
                continue
            if not re.match(r"\s*\{", s[m.end() - 1:m.end() + 40]):
                continue
            names = [re.findall(r"\w+", x)[-1] if re.findall(r"\w+", x) else ""
                     for x in m.group(3).split(",")]
            bodies.append((f, name, names, m.end() - 1, body_end(s, m.end() - 1)))
    rx = lambda: re.compile(r"(?<![\w.>])(" + "|".join(map(re.escape, adders)) + r")\s*\(")
    grew = True
    while grew:  # wrappers of wrappers
        grew = False
        r = rx()
        for f, name, names, b0, b1 in bodies:
            if name in adders:
                continue
            for m in r.finditer(srcs[f], b0, b1):
                args = split_args(srcs[f], m.end() - 1) or []
                k = adders[m.group(1)]
                a = re.sub(r"^\((?:[^()]|\([^()]*\))*\)\s*", "", args[k]) if k < len(args) else ""
                if a in names:
                    adders[name] = names.index(a)
                    grew = True
                    break
    rows = []
    r = rx()
    for f, s in sorted(srcs.items()):
        for m in r.finditer(s):
            line_start = s.rfind("\n", 0, m.start()) + 1
            if re.match(r"\s*(#|extern\b)", s[line_start:m.start()]) or s[m.end():m.end() + 1] == "*":
                continue
            args = split_args(s, m.end() - 1)
            k = adders[m.group(1)]
            if not args or k >= len(args):
                continue
            a = args[k]
            while True:  # casts and &
                b = re.sub(r"^\((?:[^()]|\([^()]*\))*\)\s*(?=[\w&(])", "", a).lstrip("&").strip()
                if b == a:
                    break
                a = b
            a = alias.get(a, a)
            if a in defs and defs[a][2] == "void":
                rows.append(("task", f, s.count("\n", 0, m.start()) + 1, a, m.group(1), "void", defs[a][3]))
    return rows


def enclosing(s, pos):
    """The DEF_RX match of the function definition that contains pos (None if not found)."""
    last = None
    for m in DEF_RX.finditer(s, 0, pos):
        last = m
    return last


def enclosing_ret(s, pos):
    """The return type of the function definition that contains pos (None if not found)."""
    last = enclosing(s, pos)
    return last.group(1).strip() if last else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tsv")
    ap.add_argument("--ovl", help="check an overlay's C (ovl/NAME and its drafts) against its own and the main ELF's definitions")
    a = ap.parse_args()
    alias = {}
    for l in open(os.path.join(ROOT, "functions.tsv")):
        f = l.split("\t")
        if len(f) >= 2 and not l.startswith("#") and f[1].split():
            alias[f[0]] = "func_" + f[1].split()[0].lower()[-8:]
    srcs = {f: strip_comments(open(os.path.join(ROOT, f), errors="replace").read()) for f in files()}
    if a.ovl:  # the overlay's definitions win over the main ELF's (none share an address); only its calls are checked
        mine = {f: strip_comments(open(os.path.join(ROOT, f), errors="replace").read()) for f in ovl_files(a.ovl)}
        srcs = dict(list(mine.items()) + list(srcs.items()))
    sdk = {f: strip_comments(open(os.path.join(ROOT, f), errors="replace").read()) for f in files(sdk=True)}
    defs = {}  # func_ name -> (params, variadic, rettype, file)
    for f, s in list(srcs.items()) + list(sdk.items()):
        for m in DEF_RX.finditer(s):
            ret, name, p = m.group(1).strip(), m.group(2), m.group(3)
            if ret in ("return", "else", "if", "while", "for", "switch") or "define" in ret:
                continue
            if name in alias:
                name = alias[name]
            if not name.startswith("func_"):
                continue
            # a definition: '{' follows (on this line or the next non-blank one)
            rest = s[m.end() - 1:m.end() + 200]
            if not (rest.startswith("{") or re.match(r"\s*(\w[^;{]*;\s*)*\{", s[m.end():m.end() + 400])):
                continue
            n, var = nparams(p)
            defs.setdefault(name, (n, var, ret, f))
    if a.ovl:
        srcs = mine
    # calls by functions.tsv names too (session 137: pppsys.c called pppStepPrograms with none of
    # its two arguments through a `(void)` prototype)
    call_rx = re.compile(r"(?<![\w.>])(func_[0-9a-f]{8}|" + "|".join(sorted(map(re.escape, alias), key=len, reverse=True))
                         + r")\s*\(")
    rows = []
    for f, s in sorted(srcs.items()):
        for m in call_rx.finditer(s):
            spelt = m.group(1)
            name = alias.get(spelt, spelt)
            if name not in defs:
                continue
            line_start = s.rfind("\n", 0, m.start()) + 1
            line = s[line_start:s.find("\n", m.start())]
            if re.match(r"\s*(#define|extern\b|[A-Za-z_][\w \t\*]*\b" + spelt + r"\s*\(\s*\)\s*;)", line):
                continue
            # a prototype at file level (`void f(void);`, `void f(), g();`): only the calls matter
            if re.match(r"[A-Za-z_][^=]*;\s*$", line) and not re.match(r"(return|else|do)\b", line):
                continue
            if (f, name) in BENIGN or (f, spelt) in BENIGN:
                continue
            n = call_args(s, m.end() - 1)
            pn, var, ret, df = defs[name]
            if n is not None and n < pn:
                rows.append(("args", f, s.count("\n", 0, m.start()) + 1, spelt, n, pn, df))
    voids = {n for n, d in defs.items() if d[2] == "void"}
    for f, s in sorted(srcs.items()):
        for m in CALL_RX.finditer(s):
            name = m.group(1)
            if name not in voids:
                continue
            # in the callee's own file the compiler sees the void, unless the call goes through
            # m2c's cast (`#define f ((s32 (*)()) f)`: fldtext.c's func_0010c720, session 135)
            if defs[name][3] == f and not re.search(r"#define\s+" + name + r"\s+\(\(", s):
                continue
            before = s[:m.start()].rstrip()
            # a value use: assigned, returned, compared, negated or passed on
            if re.search(r"(=|\breturn|[(,!<>+\-*/&|?:])$", before) and not re.search(r"\(\s*\*\s*\)\s*\(\s*\)\s*\)$|\)\s*\($", before):
                # `if (f(...))` and `g(f(...))` are uses; `((f(...)` is most likely a cast's
                if re.search(r"\(\s*\($", before):
                    continue
                # a statement after `case X:`, `default:` or a label is not a use
                seg = before[max(before.rfind(";"), before.rfind("{"), before.rfind("}")) + 1:].strip()
                if re.match(r"(case\b[^?]*|default|[A-Za-z_]\w*)\s*:$", seg):
                    continue
                line_start = s.rfind("\n", 0, m.start()) + 1
                line = s[line_start:s.find("\n", m.start())]
                if re.match(r"[A-Za-z_][^=]*;\s*$", line) and not re.match(r"(return|else|do)\b", line):
                    continue  # a prototype
                if before.endswith("return") and enclosing_ret(s, m.start()) == "void":
                    continue  # `return f();` in a void function passes nothing on
                encl = enclosing(s, m.start())
                if (f, name) in BENIGN or (encl and (f, name, encl.group(2)) in BENIGN):
                    continue
                rows.append(("ret", f, s.count("\n", 0, m.start()) + 1, name, "value used", "void", defs[name][3]))
    rows += task_rows(srcs, defs, alias)
    for r in rows:
        print("\t".join(str(x) for x in r))
    print("%d calls with too few arguments, %d value uses of a void function, %d void tasks"
          % (sum(1 for r in rows if r[0] == "args"), sum(1 for r in rows if r[0] == "ret"),
             sum(1 for r in rows if r[0] == "task")), file=sys.stderr)
    if a.tsv:
        os.makedirs(os.path.dirname(a.tsv), exist_ok=True)
        with open(a.tsv, "w") as fh:
            fh.write("kind\tfile\tline\tcallee\tpassed\tdefined\tdefinition\n")
            for r in rows:
                fh.write("\t".join(str(x) for x in r) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
