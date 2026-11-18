# Autopilot state: Kingdom Hearts Final Mix (kh1-vita)

Written by the port-autopilot coordinator (vita-port-kit `playbooks/port-autopilot`) at the end of every tick and
committed on the `autopilot` branch. The JSON block is what the tools read
(`autopilot.py check autopilot/state.md`); the notes under it are for people.

```json
{
  "version": 1,
  "game": "kh1",
  "phase": 8,
  "workers": [
    {
      "issue": 170,
      "branch": "auto/170-1",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-auto-170",
      "pids": [],
      "started_at": "2026-11-18T12:30:00Z",
      "files": [
        "tests/port_selftest.sh"
      ],
      "agent": "a90d1baba04480f57",
      "last_commit_at": "2026-11-18T12:20:44+00:00",
      "reported": true,
      "gated": true
    },
    {
      "issue": 178,
      "branch": "auto/178-1",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-auto-178",
      "pids": [],
      "started_at": "2026-11-18T13:15:00Z",
      "files": [
        "tools/vita/hw.game"
      ],
      "agent": "a301f83a3d87a0d51",
      "reported": true,
      "gated": true
    }
  ],
  "last_good": "0e9ef03f90c5007c477d1a07735bf1b04313bb94",
  "baselines": {
    "run_dir": "/Users/shayvandam/Projects/kh1-vita/runtime/autopilot/runs/batch-1",
    "commit": "0e9ef03f90c5007c477d1a07735bf1b04313bb94"
  },
  "hardware_runs": [
    {
      "date": "2026-11-18",
      "commit": "",
      "vpk": "0.0.170 (owner's build, not autopilot's)",
      "sha1": "",
      "fps": {
        "di-room10": 29.7,
        "di-room0": 26.4,
        "di-room2": 21.9,
        "di-room3": 21.1
      },
      "log": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-pull-20261118T1342/kh1.log",
      "note": "owner's free play on Destiny Islands; pulled read-only; pictures/s per room over the whole stay"
    },
    {
      "date": "2026-11-18",
      "commit": "",
      "vpk": "0.0.170 (owner's build, not autopilot's)",
      "sha1": "",
      "fps": {
        "tt-room10": 19.6,
        "tt-room0": 18.8,
        "tt-room24": 24.1,
        "tt-room1": 24.6,
        "tt-room25": 25.7
      },
      "log": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-pull-20261118T1415/kh1.log",
      "note": "owner's free play in Traverse Town; pulled read-only"
    }
  ],
  "perf_candidates": [],
  "owner_decisions": [],
  "attempts": {},
  "blocked": [],
  "issues_filed": {
    "date": "2026-11-18",
    "phase": 8,
    "count": 15
  },
  "round": {
    "n": 1,
    "base_run_dir": "/Users/shayvandam/Projects/kh1-vita/runtime/autopilot/runs/batch-1",
    "base_commit": "0e9ef03f90c5007c477d1a07735bf1b04313bb94",
    "started_at": "2026-11-18T12:10:00Z",
    "filed": 14,
    "investigated": false
  },
  "rounds_without_gain": 0,
  "hardware_pending": null,
  "job": {
    "kind": "batch",
    "issue": null,
    "step": 3,
    "pid": 50478,
    "out": "/Users/shayvandam/Projects/kh1-vita/runtime/autopilot/runs/batch-2",
    "started_at": "2026-11-18T14:10:00Z"
  },
  "batch": {
    "n": 2,
    "branch": "autopilot-batch-2",
    "base": "1715a94caccb53cebff9e34dbbfc64a6c081077f",
    "issues": [
      140,
      172,
      174,
      176,
      175
    ],
    "merges": [
      "3281f28c",
      "e3900842",
      "ded2c1fa",
      "fc335368",
      "71df85f3"
    ],
    "step": "testing"
  },
  "external": [
    164
  ],
  "owner_login": "ShayVD",
  "push_autopilot": true
}
```

Fields: `workers[]` = {issue, branch, worktree, pids, started_at, last_commit_at, files, agent, reported} (`agent` is
the coordinator's Agent id for the worker; `reported` is true once it has reported and waits for its gate);
`baselines` = the Vita3K run folder (an absolute path) and commit the gate compares against; `hardware_runs[]` =
{date, commit, vpk, sha1, fps: {scene: n}}; `perf_candidates[]` = {title, expected, issue}; `owner_decisions[]` =
{issue, question, default_taken, switch}; `attempts` = {"issue number": tries}; `blocked` = the issue numbers the
coordinator labelled `blocked` (a number whose label is gone was unblocked by the owner); `round` = {n, base_run_dir,
base_commit, started_at, filed, investigated}: the current round in phases 8-9, measured against `base_run_dir`;
`hardware_pending` = {since, commit, step} while a hardware checkpoint pauses dispatch, else null; `job` = {kind,
issue, step, pid, out, started_at} while a coordinator job runs in the background, else null; `batch` = {n, branch,
base, issues, merges, step} while `build_mode` is `batched` and gated branches wait for one shared build, else null. Times (`started_at`,
`last_commit_at`) are ISO 8601; with no offset they are UTC.

`issues_filed` = {date, phase, count}: how many issues were filed on that **UTC** date (YYYY-MM-DD) in that
phase. The limit (`max_issues_per_day`, 20) applies per phase per day; a stale date or another phase leaves the
full limit.

Tool exit codes (`autopilot.py`): 0 ok, 1 check errors, 2 usage, 3 unreadable input; for `stop-check`, 10 =
continue.

## Notes

(The coordinator's short log: one line per tick that changed something.)

- Others' issues (the owner, 2026-11-18): an open issue authored by anyone but `owner_login`, or assigned to anyone but `owner_login`, is never labelled, commented on or dispatched unless the owner says so in chat. The coordinator drops them (and `external[]`) from `$I` before `pick` and `stop-check`. No `needs-owner` labels for them.
- Push (the owner, 2026-11-18: "yes push autopilot after merges"): after each merge into `autopilot` (a batch or a revert), `git push origin autopilot`. Nothing else is pushed; no PRs.
- `external[]` (kh1-vita addition): open issues another session works on; the coordinator drops them from `$I` before `pick` and never dispatches them. #164 (2026-11-18, the owner).
- Vita3K: `shot=` pictures are black and kh1 has no window-capture hold protocol, so gate step 4 (pictures) is off (`shots.enabled: false`) until it does. kh1 logs no `vpk-perfcount` lines yet, so gate step 5 skips (BASE has none) until a phase-8 issue adds them.
- Disc: `out/en.iso` (out -> build/work, ignored), not runtime/; AGENTS.md allows runtime/ and build/.
- 2026-11-18T09:55Z phase 8: started at phase 8; labelled #121 #122 #123 #140 phase-8, #124 #149 #165 phase-9, #126 #127 needs-owner (another account); filed #168 (perfcount); worker on #168; baseline VPK build of e2a8526e running. Vita3K: none yet.
- 2026-11-18T10:05Z phase 8: owner: others' issues are left alone; removed needs-owner from #126 #127 (comments gone) and the phase labels from #121-#124 (assigned to ggdrn).
- 2026-11-18T10:57Z phase 8: baseline VPK built (e2a8526e, 0.8.211, copy runtime/autopilot/vpk/autopilot-e2a8526e.vpk); di route running in Vita3K.
- 2026-11-18T11:00Z phase 8: baseline base-e2a8526e (di: stop at frame 6000 in 112 s, no counters yet); last_good set; round 1 started (investigation waits for #168's counters). Vita3K: 0 failures.
- 2026-11-18 phase 8: #168 gated into batch 1; batch tested now, ahead of a full pool, because round 1 needs its counters. Build in ../kh1-vita-batch (build/ -> MAIN/build; make deps needed there first).
- 2026-11-18T11:50Z phase 8: filed #170-#173 from #168's report (kit gnu89 note left for vita-port-kit); worker on #140 (runs alone: no Files:); batch 1 build (with make deps) running. Vita3K: 0 failures.
- 2026-11-18T12:10Z phase 8: the start used a stale local main (133 behind origin/main; #140's worker found #136's code missing). Merged origin/main b2f19f0a into autopilot; old baseline base-e2a8526e dropped (stale tree); batch 1 re-merged (vitagl.c include conflict resolved) and rebuilding; it becomes the baseline if it passes. #140 worktree removed, no attempt counted (coordinator's setup error).
- 2026-11-18T12:15Z phase 8: #140 re-dispatched on auto/140-2 from the current base.
- 2026-11-18 phase 8: batch 1 built (ec175b14, 0.8.212); di route running.
- 2026-11-18T12:10Z phase 8: batch 1 passed (di stop at 6000 in 112 s, 20 perfcount lines); merged #168, closed it; batch-1 run is the baseline and round 1's base. Next question: only 14 draws/frame in frames 4800-6000 of the di route looks like a still or loading screen, not the islanders' room. Vita3K: 0 failures.
- 2026-11-18T12:15Z phase 8: the di route stays on the title in Vita3K (one room change, world 0; natmap counters 0): filed #174 (p0) for gameplay routes; it runs after #140 (which runs alone).
- 2026-11-18T12:30Z phase 8: #140 gated into batch 2 (open); filed #175 (host container recipe); workers on #174 #170 #172 #173 #175. Vita3K: 0 failures.
- 2026-11-18 phase 8: #172 gated into batch 2. Kit follow-up (vendor.sh per-path commits) belongs in vita-port-kit, not filed here.
- 2026-11-18T13:00Z phase 8: #174 gated into batch 2 (routes di/tt/tt2, scenes in Traverse Town; Vita3K needs ux0:data/kh1/mc-autopilot, a copy of runtime/vita-mc0); filed #176 (di_start truncation), #177 (tt2 freeze). Baseline must be rebuilt on the new routes after batch 2.
- 2026-11-18 phase 8: #176 gated into batch 2 (now #140 #172 #174 #176; its Vita3K check is in reports/176-1.md); filed #178 (hw.game sets di_start.txt aside).
- 2026-11-18T13:25Z phase 8: #175 gated into batch 2; batch 2 full (#140 #172 #174 #176 #175), testing: build running. Test = routes di/tt/tt2 + #176's stale-script check.
- 2026-11-18 phase 8: #178 reported and gated (steps 0, 1, 6); waits for batch 3 while batch 2 tests.
- 2026-11-18T13:50Z phase 8: owner's Vita play (build 0.0.170) pulled read-only: rooms under 30 pictures/s; filed #179 (room 2 texture-lookup stall, ~60 s at ~5/s) and #180 (room 3 game-code stall, ~12 s at 0-10/s).
- 2026-11-18 phase 8: #173 incomplete only because tests/port_selftest.sh was missing from its Files (coordinator's scoping): Files widened, no attempt counted; branch auto/173-1 kept with reports/173-1-selftest.patch; it is picked again once #170 frees the file.
- 2026-11-18 phase 8: #170 gated (make test on macOS exit 0, 1m40); waits for batch 3 with #178; filed #181 (crossfade guard).
- 2026-11-18T14:10Z phase 8: batch 2 built (71df85f3); routes di/tt/tt2 + #176 stale-script check running (runtime/autopilot/batch2-test.sh).
- 2026-11-18T14:25Z phase 8: owner's second Vita play (Traverse Town, 0.0.170) pulled read-only; filed #182 (GS worker frame op 8132ab4d, 30-45 ms a frame) and #183 (room 10 DMA walks, ~880 draws a picture).
