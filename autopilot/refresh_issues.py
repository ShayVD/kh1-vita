#!/usr/bin/env python3
"""The loop's local issue lists, from gh's: refresh_issues.py ALL.json OUT.json autopilot/external-issues.json [OWNER]

Keeps the owner's issues nobody else is assigned to, and adds the issues other people filed that external-issues.json
lists under "work", with its labels and its Files / Done when / Notes sections. Leaves out what is listed under
"left" (somebody else works on it). Only the local list is changed."""
import json
import sys

src, out, ext = sys.argv[1:4]
owner = sys.argv[4] if len(sys.argv) > 4 else "ShayVD"
over = json.load(open(ext))
keep, added, unknown = [], [], []
for x in json.load(open(src)):
    n, mine = str(x["number"]), x["author"]["login"] == owner
    if n in over.get("left", {}):  # somebody else works on it: never offered to `pick`
        continue
    eligible = mine and all(a["login"] == owner for a in x["assignees"])
    local = over.get("local", {}).get(n) if eligible else None
    if eligible and not local:
        keep.append(x)
    elif local or (not mine and n in over["work"]):
        w = local or over["work"][n]
        x["labels"] = x["labels"] + [{"name": l} for l in w["labels"]]
        x["body"] = "\n".join(
            [x["body"] or "", "", "## Files", ""] + [f"- `{f}`" for f in w["files"]]
            + (["", "Depends on: " + ", ".join(f"#{d}" for d in w["depends"])] if w["depends"] else [])
            + ["", "## Done when", ""] + [f"- {d}" for d in w["done"]]
            + ["", "## Notes", ""] + [d if d.startswith("kb:") else f"- {d}" for d in w["notes"]])
        if local:
            keep.append(x)
            continue
        x["author"] = {"login": owner, "filed_by": x["author"]["login"]}
        x["assignees"] = []
        keep.append(x)
        added.append(n)
    elif not mine and n not in over["covered"]:
        unknown.append(f"#{n} {x['title']}")
json.dump(keep, open(out, "w"))
print(f"{len(keep)} issues, {len(added)} filed by others: {' '.join('#' + n for n in added)}")
for u in unknown:
    print("new, not queued yet:", u)
