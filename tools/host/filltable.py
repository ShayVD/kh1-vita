#!/usr/bin/env python3
"""The fill of one picture, per pass and per draw kind, from a host run of the GPU stand-in.

A run of the kh1-arm-gxm (or kh1-gxmcheck) binary with KH1_HOST_GXM=N KH1_HOST_GXM_CALLS=1 prints, for each picture
it rasterises, the frame's calls (begin_scene / set_programs / draw ...), its pipelines, and one line a rasterised
draw: the pixels it covered, the ones its shader discarded, the ones that failed depth (tests/host/gxm_mock.c; with
this branch also the ones it wrote without changing the target).  This joins the two lists (the draws are rasterised
in the calls' order) and prints, for the frame asked for:

  - a row a scene: target, draws, covered pixels in screens of that target, blended / alpha-tested / opaque
  - a row a draw kind (the pipeline's text) within each target kind
  - the largest single draws

    python3 tools/host/filltable.py RUN.log [--frame F] [--top 12] [--md]

Without --frame the first frame with a calls dump is taken.  docs/native-plan.md "The GPU's fill ...".
"""
import argparse
import re
import sys
from collections import OrderedDict, defaultdict

PIX = re.compile(r"kh1-gxm-mock:     (\d+) pixels covered, (\d+) discarded, (\d+) failed depth, (\d+) unchanged, call (\d+), hides (\d+)")
RASTER = re.compile(r"kh1-gxm-mock: raster frame (\d+)")
CALL = re.compile(r"kh1-gxm-mock:   (begin_scene|end_scene|set_programs|draw|set_texture|set_region|target_upload|pal_readback|blit|tex_upload|pal_fill|set_uniforms)\b(.*)")
PIPE = re.compile(r"kh1-gxm-mock:   pipe (\d+): (.*)")
HASH = re.compile(r"kh1-gxm-mock: frame (\d+): (display|3d) target")
COST = re.compile(r"kh1-gxm-cost: frame (\d+) scene")


def frames(path):
    """Yield (frame, pixel lines, call lines, pipes) for each picture with a calls dump."""
    pix, calls, pipes = [], [], {}
    with open(path, errors="replace") as f:
        for line in f:
            m = RASTER.match(line)
            if m:
                pix = []
                continue
            m = PIX.match(line)
            if m:
                pix.append(tuple(int(x) for x in m.groups()))
                continue
            m = CALL.match(line)
            if m:
                calls.append((m.group(1), m.group(2).strip()))
                continue
            m = PIPE.match(line)
            if m:
                pipes[int(m.group(1))] = m.group(2).strip()
                continue
            m = HASH.match(line)
            if m:
                if calls:
                    yield int(m.group(1)), pix, calls, pipes
                    pix, calls, pipes = [], [], {}


def kind_of(pipe):
    """blended / tested / opaque, from the pipeline's text."""
    head = pipe.split("|")[0]
    if re.search(r"\b(add|sub|rsub)/", head) or " fetch " in pipe + " ":
        return "blended"
    if "discard" in pipe:
        return "tested"
    return "opaque"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--frame", type=int)
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--md", action="store_true")
    a = ap.parse_args()
    got = None
    for fr, pix, calls, pipes in frames(a.log):
        if a.frame is None or fr == a.frame:
            got = (fr, pix, calls, pipes)
            break
    if not got:
        sys.exit("filltable: no calls dump%s in %s" % (" for frame %d" % a.frame if a.frame is not None else "", a.log))
    fr, pix, calls, pipes = got
    ndraw = sum(1 for op, _ in calls if op == "draw")
    bycall = defaultdict(lambda: [0, 0, 0, 0, 0, 0])  # a call's sceGxmDraws summed; [4]: rasterised
    for cov, disc, zf, same, call, hid in pix:
        e = bycall[call]
        e[0] += cov; e[1] += disc; e[2] += zf; e[3] += same; e[4] = 1; e[5] += hid
    scenes, cur, pipe, tex = [], None, None, ""
    nskip = 0
    for ci, (op, rest) in enumerate(calls):
        if op == "begin_scene":
            m = re.match(r"(.*?) \(([0-9a-f]+)\).*? (\d+) x (\d+) load (\w+)", rest)
            cur = dict(name=m.group(1), w=int(m.group(3)), h=int(m.group(4)), load=m.group(5), draws=[], depth="depth" in rest,
                       dload="depth LOAD" in rest)
            scenes.append(cur)
            pipe, tex = None, ""
        elif op == "end_scene":
            cur["store"] = rest
            cur = None
        elif op == "set_programs":
            pipe = int(re.match(r"pipe (\d+)", rest).group(1))
        elif op == "set_texture":
            tex = rest
        elif op == "draw":
            p = bycall[ci]
            nskip += not p[4]
            if cur is not None:
                cur["draws"].append(dict(pipe=pipes.get(pipe, "?"), cov=p[0], disc=p[1], zf=p[2], same=p[3], skipped=not p[4], hid=p[5], what=rest,
                                         tex=tex, native="native" in rest))
    sep = " | " if a.md else "  "

    def row(cells):
        print(("| " if a.md else "") + sep.join(str(c) for c in cells) + (" |" if a.md else ""))

    print("frame %d: %d scenes, %d draws (%d not rasterised by the stand-in: counted as 0 pixels)" % (fr, len(scenes), ndraw, nskip))
    hdr = ["scene", "target", "size", "colour load", "draws", "covered px", "screens", "blended", "alpha-tested", "opaque", "discarded", "failed depth",
           "written unchanged", "hidden later"]
    row(hdr)
    if a.md:
        row(["---"] * len(hdr))
    tot = defaultdict(int)
    for i, s in enumerate(scenes):
        k = defaultdict(int)
        for d in s["draws"]:
            k[kind_of(d["pipe"])] += d["cov"]
            k["cov"] += d["cov"]
            k["disc"] += d["disc"]
            k["zf"] += d["zf"]
            k["same"] += d["same"]
            k["hid"] += d["hid"]
        for x in k:
            tot[x] += k[x]
        tot["draws"] += len(s["draws"])
        tot["load"] += s["w"] * s["h"] if s["load"] == "LOAD" else 0
        cells = [i, s["name"], "%d x %d" % (s["w"], s["h"]), s["load"], len(s["draws"]), k["cov"], "%.2f" % (k["cov"] / (s["w"] * s["h"])),
                 k["blended"], k["tested"], k["opaque"], k["disc"], k["zf"]]
        cells += [k["same"], k["hid"]]
        row(cells)
    cells = ["", "all", "", "%d px loaded" % tot["load"], tot["draws"], tot["cov"], "", tot["blended"], tot["tested"], tot["opaque"], tot["disc"], tot["zf"]]
    cells += [tot["same"], tot["hid"]]
    row(cells)
    print()
    by = OrderedDict()
    for s in scenes:
        for d in s["draws"]:
            key = (s["name"], d["pipe"] + (" [native]" if d["native"] else ""))
            e = by.setdefault(key, defaultdict(int))
            e["n"] += 1
            e["cov"] += d["cov"]
            e["disc"] += d["disc"]
            e["zf"] += d["zf"]
            e["same"] += d["same"]
            e["dead"] += d["cov"] > 0 and d["disc"] + d["zf"] + d["same"] == d["cov"]
            e["skip"] += d["skipped"]
    hdr = ["target", "draw kind (pipeline)", "kind", "draws", "covered px", "discarded", "failed depth", "written unchanged", "draws with no effect", "not rasterised"]
    row(hdr)
    if a.md:
        row(["---"] * len(hdr))
    for (name, pipe), e in sorted(by.items(), key=lambda kv: -kv[1]["cov"]):
        cells = [name, "`%s`" % pipe if a.md else pipe, kind_of(pipe), e["n"], e["cov"], e["disc"], e["zf"], e["same"], e["dead"], e["skip"]]
        row(cells)
    print()
    print("largest draws:")
    alld = [(d, i) for i, s in enumerate(scenes) for d in s["draws"]]
    for d, i in sorted(alld, key=lambda x: -x[0]["cov"])[: a.top]:
        print("  scene %d: %d px (%d discarded, %d failed depth, %d unchanged; covers %d blended / tested writes): %s; %s; %s" % (
            i, d["cov"], d["disc"], d["zf"], d["same"], d["hid"], d["what"], d["pipe"], d["tex"]))
    dead = [(d, i) for d, i in alld if d["cov"] > 0 and d["disc"] + d["zf"] + d["same"] == d["cov"]]
    print()
    print("draws with no effect (every covered pixel discarded, failed depth or written unchanged): %d, %d px" % (
        len(dead), sum(d["cov"] for d, _ in dead)))
    for d, i in sorted(dead, key=lambda x: -x[0]["cov"])[: a.top]:
        print("  scene %d: %d px (%d discarded, %d failed depth, %d unchanged): %s; %s; %s" % (
            i, d["cov"], d["disc"], d["zf"], d["same"], d["what"], d["pipe"], d["tex"]))


if __name__ == "__main__":
    main()
