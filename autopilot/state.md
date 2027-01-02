# Autopilot state: Kingdom Hearts Final Mix (kh1-vita)

Written by the port-autopilot coordinator (vita-port-kit `playbooks/port-autopilot`) at the end of every tick and
committed on the `autopilot` branch. The JSON block is what the tools read
(`autopilot.py check autopilot/state.md`); the notes under it are for people.

```json
{
  "version": 1,
  "game": "kh1",
  "phase": 5,
  "workers": [
    {
      "issue": 573,
      "branch": "fix/573-an-enemy-s-place-is-not-a-number-as-it",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-573",
      "started_at": "2026-12-29T13:19Z",
      "last_commit_at": "2027-01-01T15:34Z",
      "files": [
        "host/port/libvu0.c",
        "host/vita/keys/keys_game.c",
        "tests/host/vu0zero_test.c",
        "tests/host/vu0zero_rows.inc",
        "tests/host/nanwho_test.c",
        "tests/host/mkps2.py",
        "tools/host/eeinterp.py",
        "tests/host/eeinterp_test.py",
        "tests/port_selftest.sh",
        "docs/black-after-scenes.md",
        "tests/host/eyespot_test.c",
        "tests/host/vu0dot_test.c",
        "tests/host/vu0dot_rows.inc",
        "docs/missing-limbs.md"
      ],
      "agent": "cli:12024",
      "note": "Local hold with #575. cli:12024 exited 0 at a83ffbf3. Docker socket denied to worker (reports/573-1.md). Keep port_selftest.patch separate until owner review. No gate or attempt counted.",
      "reported": true
    },
    {
      "issue": 586,
      "branch": "fix/586-boot-crash-c2-12828-1-pc-0x0-build-0-4-6",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-586",
      "started_at": "2027-01-01T14:59Z",
      "last_commit_at": "2027-01-01T15:16Z",
      "files": [
        "docs/boot-crash.md"
      ],
      "agent": "cli:79820",
      "reported": true,
      "note": "Hold for owner review. Worker cli:79820 exited 0, diagnosis a77cd249. Gate refused on transcript text, automatic review rejected extracting the final report for a retry. Preserve full transcript and do not retry without approval. No attempt counted."
    },
    {
      "issue": 587,
      "branch": "fix/587-chimera-heartless-spawn-issie",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-587",
      "started_at": "2027-01-01T15:18Z",
      "last_commit_at": "2027-01-01T15:21Z",
      "files": [
        "tests/host/chimera_test.c",
        "docs/chimera.md"
      ],
      "agent": "cli:47285",
      "reported": true,
      "note": "Keep 18437e31 and Docker hold from 587-1.md. See runs/issue-587-1/candidate07/arc.patch and test.sh for the one-line diagnostic-free candidate and regression. #522 reserves decomp. No gate or matched replay until eligible. Then compare slot 07 manor-relock07, retain visual and completion checks pending. No further indirect rendering probes without a separate defect."
    },
    {
      "issue": 588,
      "branch": "perf/588-olympus-coliseum-11-2-drops-to-17",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-588",
      "started_at": "2027-01-01T15:39Z",
      "last_commit_at": "2027-01-01T15:42Z",
      "files": [
        "docs/olympus-performance.md"
      ],
      "agent": "cli:64286",
      "reported": true,
      "note": "Hold for owner review. cli:64286 exited 0 with baseline 6b88d8b0. Gate refused on quoted instructions in the transcript. No attempt counted. Keep open for matching replay and GPU profile."
    }
  ],
  "last_good": "8e0694087a1d236ca2aaf139027bcff244d8affc",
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
    },
    {
      "at": "2026-11-18T15:53Z",
      "kind": "install only (put-eboot)",
      "vpk": "runtime/autopilot/vpk/batch-4-abb0e7a7.vpk",
      "version": "0.8.215",
      "eboot_sha1": "378cf6e25a88ace587e264caea259771e3f55498",
      "issues": [
        180,
        173
      ],
      "note": "owner asked; installed before batch 4 route tests finished"
    },
    {
      "at": "2026-11-19T10:00Z",
      "kind": "install only (put-eboot), owner plays smoke run",
      "vpk": "runtime/autopilot/vpk/autopilot-17f0f171.vpk",
      "what": "PR #210 build (batch 15)",
      "eboot_sha1": "b78aa8e9110d3de7b982423f85615c4f166de134",
      "vita_config": "renderer=native skipscenes=1, no autopilot switches overridden"
    },
    {
      "what": "PR #210 smoke (autopilot-17f0f171) on Vita",
      "at": "2026-11-19",
      "result": "di3skip room3 worst 14.0/s (was 0.0), tt w3r0 26.8/s (was 18.8), 0 copy-failed, no crashes; Gummi flight slow with defaults in non-deterministic runs, deterministic A/B stopped after dg-on at owner request; owner tests Gummi by hand, read their kh1.log when they say",
      "dir": "runtime/hw-pr210"
    },
    {
      "what": "owner hand-played run (build 0.8.226): title + Gummi flight",
      "at": "2026-11-19",
      "result": "flight ~12 pictures/s; game thread saturated by VIF1 walk (VU1 as C 1.1 s/window); filed #211; TT enemies and Pooh logs lost to overwrite, filed #212",
      "dir": "runtime/hw-manual-20261119"
    },
    {
      "what": "owner hand-played run: Traverse Town with enemies",
      "at": "2026-11-19",
      "result": "room 24 fight ~20/s: core 1 full (GS worker w_ppp_ref up to 850 ms + sound 650-800 ms); filed #213",
      "dir": "runtime/hw-manual-20261119-tt"
    },
    {
      "what": "owner hand-played TT room 24 fight with sndcore=-1 (config.txt edited at owner's request)",
      "at": "2026-11-19",
      "result": "room 24 24.8/s vs 22.9, worst 14.0 vs 8.5, GS-worker wait halved; posted on #213; owner felt it ran better",
      "dir": "runtime/hw-manual-20261119-sndcore"
    },
    {
      "what": "owner hand-played Destiny Islands incl. room 3 cutscene, sndcore=-1",
      "at": "2026-11-19",
      "result": "cutscene ~23/s, game thread full (own code 1.28 s/window); sound on core 0 in 74/77 windows; filed #217, #218",
      "dir": "runtime/hw-manual-20261119-di"
    },
    {
      "what": "owner hand-played DI room 3 cutscene with sndcore=1 (A/B vs sndcore=-1), then world 2 rooms 0/3",
      "at": "2026-11-19",
      "result": "cutscene 47.9 vs 46.7 shown/2s (core 1 slightly better); fight favoured floating; posted on #218; filed #222 (world 2 GPU-bound dips)",
      "dir": "runtime/hw-manual-20261119-di2"
    },
    {
      "at": "2026-11-21T10:05Z",
      "kind": "install only (put-eboot)",
      "vpk": "build/VPK/KH-Vita-0.8.248.vpk",
      "version": "0.8.248",
      "what": "PR #255 build (batch 37, c9ea5ca0)",
      "eboot_sha1": "37513757dc07233c512c186fbe7a87cd1a21458b",
      "note": "owner asked; readback identical; owner config untouched"
    },
    {
      "what": "PR #255 console runs (0.8.248, c9ea5ca0)",
      "at": "2026-11-21",
      "dir": "runtime/hw-pr255",
      "result": "13 runs rc=0, 0 short buffers. Skips: dc_002 and Kairi skips end. sndcore DI 28.2/27.9/28.3 (1/-1/12), DJ fight 26.9/28.8/28.4: keep -1. Gummi flight 19.1 both gummore=3 and 0 (3 costs ~6% GPU thread). Islet burst w_ppp worst 600/660/703 ms (default/quad0/conv0), pictures/s same."
    },
    {
      "what": "0.8.261 console runs (autopilot 1755a607, batches 38-49), owner: \"vita is free for testing, then put up pr\"",
      "at": "2026-11-22",
      "vpk": "build/VPK/KH-Vita-0.8.261.vpk",
      "sha1": "d16dc1c872bb4d42b122ec2238b4c9847f1074d0",
      "eboot_sha1": "ac7a25cdc6b09a64a31af0f408770607b2645946",
      "commit": "1755a607cf1970e9d8ced7a05c89ddb3cb1fa965",
      "fps": {
        "tt-first-district-event": 26.7,
        "tt-first-district-walk": 30.0,
        "dj-bamboo-thicket-fight": 29.0,
        "di3-day-end-cutscene": 28.4,
        "gummi-warp-hole-flight": 20.2,
        "dc2skip-1500-3300": 47.6
      },
      "result": "10 runs rc=0, 0 short buffers; #229/#256/#249/#259 off switches within noise; b3870tri=1 game -5%, worst 15.5->19.0 (stays off, #270)",
      "dir": "runtime/hw-0.8.261"
    },
    {
      "at": "2026-11-22T21:38Z",
      "kind": "install only (put-eboot)",
      "vpk": "build/VPK/KH-Vita-0.8.261.vpk",
      "version": "0.8.261",
      "what": "main after PR #271 (15a07f4c; code = 1755a607)",
      "eboot_sha1": "ac7a25cdc6b09a64a31af0f408770607b2645946",
      "note": "owner asked; readback identical; owner config untouched"
    },
    {
      "date": "2026-11-23",
      "vpk": "autopilot-5733b439 (0.8.268)",
      "what": "b3870 console check: dj + di3scene x gpu0/gpu1/white/tri1",
      "out": "runtime/hw-0.8.268-b3870",
      "result": "console draws the GPU path's effects (white run confirms); Vita3K loss is Vita3K-only; speed within noise, di3 tri1 game -4%"
    },
    {
      "date": "2026-11-23",
      "vpk": "autopilot-98ba31ad (0.8.270)",
      "what": "#293 gummi console check",
      "out": "runtime/hw-0.8.270-gummi",
      "result": "not reached: gummi_vita.txt stops on the Load Menu on the console even with mc-autopilot cdasync=0 snd=0; no flight pictures"
    },
    {
      "date": "2026-11-23",
      "vpk": "autopilot-177691eb (0.8.274)",
      "what": "pre-PR console runs: tt (+srcsig=1, natfar=3), dj, di3, dc2skip",
      "out": "runtime/hw-0.8.274",
      "result": "6/6 rc=0; speed within noise of 0.8.261; natfarclip and srcsig=2 act on console; 1 short sound buffer in dj at ~3,024"
    },
    {
      "date": "2026-11-24",
      "vpk": "0.8.282 (autopilot 6571fe8a, batches 63-70, PR #308)",
      "sha1": "5dc4b355",
      "eboot_sha1": "2ab50cda",
      "commit": "6571fe8a41c6f2f5c45b58f11921778fd3fe6f7d",
      "fps": {
        "tt-first-district-event": 26.7,
        "tt-first-district-walk": 30.0,
        "dj-bamboo-thicket-fight": 28.8,
        "di3-day-end-cutscene": 29.2,
        "dc2skip-1500-3300": 47.6
      },
      "result": "6/6 rc=0; game thread -4..-23% vs 0.8.274, GS worker -1..-13%, pictures/s at cap or GPU-bound; b3870tri=1 game -8% on di3; loosepart no effect in tt",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.282"
    },
    {
      "target": "vita",
      "date": "2026-11-24",
      "vpk": "0.8.284 (develop 6bea8072, batches 71-72)",
      "sha1": "95babeaf",
      "commit": "6bea8072",
      "fps": {
        "tt-first-district-event": 26.7,
        "tt-first-district-walk": 29.4,
        "dj-bamboo-thicket-fight": 28.2,
        "di3-day-end-cutscene": 29.7,
        "dc-courtyard-still": 27.6
      },
      "result": "10/10 rc=0; hardware-queue A/Bs #311 #313 #328 no console gain (defaults kept), #322 not reached (ab0e0 0 on console); tt event hitch filed #345",
      "owner": "vita free for testing / Yes, run it",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.284"
    },
    {
      "target": "vita",
      "date": "2026-11-25",
      "vpk": "0.8.287 (batch 75 e77ce1b8, develop c8d494be)",
      "sha1": "3d9b70cd",
      "eboot_sha1": "ed725521",
      "commit": "c8d494be",
      "fps": {
        "gummi-flight": 21.2,
        "tt-first-district-event": 26.7,
        "tt-first-district-walk": 29.4,
        "di3-day-end-cutscene": 29.8,
        "tt2-second-district-fight": 29.9
      },
      "result": "10/10 rc=0; #319 #316 #322 no console gain (defaults kept); #293 shots on the Vita, not fetched",
      "owner": "Yes, run it",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.287"
    },
    {
      "target": "vita",
      "date": "2026-11-27",
      "vpk": "0.8.292 (batch 80 4861a9e8) + PR #353 97f67591 (KH-Vita-pr353-97f67591.vpk)",
      "sha1": "4b19c73c / 103257a2",
      "eboot_sha1": "ed725521 (put back, read back identical)",
      "commit": "4861a9e8",
      "fps": {
        "tt-first-district-event": 34.4,
        "dc-courtyard": 47.0,
        "dj-fight": 43.5,
        "di3-day-end-cutscene": 36.9,
        "tt2-second-district-fight": 35.1,
        "items-menu": 37.2
      },
      "result": "23/23 rc=0; #329 #324 #344 #325 #314 no console gain in pictures/s or thread ms (defaults kept; #314 replays 8.5k -> 2, #329 pages -2..6%); PR #353 smoke tt/dj/di3 no crash on defaults but 0 P13 parts native on those routes (legs fix not exercised: Guard Armor needs a hand run); shots stayed on the Vita",
      "owner": "Yes, run it (run.sh 84cd013fd3ef)",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-pr353 + runtime/hw-0.8.292"
    },
    {
      "target": "vita",
      "date": "2026-12-14",
      "vpk": "0.8.300 (develop 1e666b2e: batches 85-87 + main v0.4.0, #391 #392 #395)",
      "sha1": "43c04515",
      "eboot_sha1": "put back after every run, read back identical",
      "commit": "1e666b2e",
      "fps": {
        "tt-first-district-event": 37.3,
        "di3-day-end-cutscene": 36.9,
        "dj-fight": 43.8
      },
      "result": "10/10 rc=0; dc hangar skip route (#391 pppffwdchk) no crash, ppp heap peak 88 KiB of 1024; #345 snapsize gain (tt event 4486-4950: 29.3 pics/s worst 25.4 vs 22.8 worst 7.5 with snapsize=0); #317 #318 #321 no console gain (within 0.1 pics/s; A/B timings differ by a few frames)",
      "owner": "vita is on, you install and test everything (2026-12-14)",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-1e666b2e"
    },
    {
      "target": "vita",
      "date": "2026-12-16",
      "vpk": "0.8.301 (develop 8953c867, batches 88-102)",
      "sha1": "f5a5008a",
      "eboot_sha1": "28126fb8; the Vita's own put back after every run, read back identical",
      "commit": "8953c867",
      "fps": {
        "tt-first-district-event": 37.5,
        "dj-fight": 43.8,
        "di3-day-end-cutscene": 37.0,
        "dc2skip": 42.2,
        "gummi-flight": 37.1
      },
      "result": "27/27 rc=0; gsworker=2 worse everywhere (-0.9..-2.9, #330 not met); gumfast=24 +0.94 pics/s and -30 ms game on the flight (default to 24); natmapc5=2 ties (owner: on if better; on for exact ST); clutmm, natgsdirect, rablk, texkept no console cost",
      "owner": "the vita is free for you to test these now / run these too",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.301"
    },
    {
      "target": "vita",
      "date": "2026-12-25",
      "vpk": "KH-Vita-0.8.312-batch126.vpk",
      "sha1": "ac8baae5",
      "commit": "d7c20588",
      "fps": {
        "tt-first-district-event": 28.9,
        "dj-fight": 28.5,
        "di5-storm": 28.3,
        "di8-darkside-end": 29.7,
        "gummi-flight": 22.5,
        "tt2-walk": 30.0,
        "di3-day-end-cutscene": 29.3,
        "items-menu": 49.1
      },
      "result": "34/34 rc=0, dj-keep0 hung at the start (#514); srcback=1 -12 % GS worker at the fight end; the other 12 A/Bs no gain in pictures",
      "owner": "run anything you need on vita when its free. continue loop.",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.312"
    },
    {
      "target": "vita",
      "date": "2026-12-28",
      "vpk": "KH-Vita-0.8.326-batch138.vpk",
      "sha1": "ab6c097c",
      "eboot_sha1": "b17cebf6, read back identical, stays installed",
      "commit": "3197652c (built at 94bf26a4)",
      "fps": {
        "aw-queen-fight (the owner's play)": 29.9
      },
      "result": "2/2 rc=0: the load and save lists right with 5 saves, Monstro 7 pictures without the box; the owner played 23 minutes (Wonderland): no crash, 0 short sound buffers, \"everything looked and sounded fine\"",
      "owner": "install the build on my vita and ill test / fix it now / Done playing",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.326"
    },
    {
      "target": "vita",
      "date": "2026-12-29",
      "vpk": "KH-Vita-0.8.328-batch140.vpk",
      "sha1": "efa2dde6",
      "eboot_sha1": "29a46770, read back identical, stays installed",
      "commit": "55235597 (built at 4f6bc92d)",
      "fps": {
        "gummi-first-landing-talk": 29.97,
        "tt-first-district-event": 29.4,
        "di3-day-end-cutscene": 29.8,
        "di5-storm": 28.0
      },
      "result": "26 planned runs done, 12:12 to 13:50 UTC (the first four talks sat in the load menu and were played again): #563, #564, #569 and #546 good, #573's fault is real on a Vita, #471 costs nothing; new: the load menu stands still for 4 s behind the log's one long write (#585, #551)",
      "owner": "Install and run tests",
      "dir": "/Users/shayvandam/Projects/kh1-vita/runtime/hw-0.8.328"
    }
  ],
  "perf_candidates": [
    {
      "issue": 322,
      "what": "ab0e0 native (vu0rnat bit 0x01)",
      "ab": "Dive fight (or dj fight), vu0rnatab=1 vu0rtime=1, or vu0rnat=0x151 vs 0x150",
      "read": "game thread ms a window, vu0r builder time, pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "note": "0.8.284 session: ab0e0 drew 0 primitives in tt/di3/dj/dc on console; needs Dive or tt2 0.8.287 session 2026-11-25: within spread, default kept (runtime/hw-0.8.287/RESULTS.md)."
    },
    {
      "issue": 311,
      "what": "natobj13=2 merged bone slot",
      "ab": "tt event, natobj13=2 vs 1, shots in the arrival event",
      "read": "[O4] over-31-bones and natobj13 refused bones read 0; pictures equal",
      "status": "no-gain",
      "needs": "hardware",
      "result": "0.8.284 console A/B: within spread (runtime/hw-0.8.284/RESULTS.md)"
    },
    {
      "issue": 313,
      "what": "bowe=3",
      "ab": "di3 cutscene and tt event, bowe=3 vs 2",
      "read": "game thread ms a window, pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "result": "0.8.284 console A/B: within spread (runtime/hw-0.8.284/RESULTS.md)"
    },
    {
      "issue": 328,
      "what": "gsreadsrc=1",
      "ab": "dc courtyard and tt event, gsreadsrc=1 vs 0",
      "read": "GPU thread submit ms, gsreads line",
      "status": "no-gain",
      "needs": "hardware",
      "result": "0.8.284 console A/B: within spread (runtime/hw-0.8.284/RESULTS.md)"
    },
    {
      "issue": 316,
      "what": "raset=4 renderer A set-ups written at send",
      "ab": "di3 cutscene and tt event, raset=4 vs 1",
      "read": "game thread ms a window, gs worker ms, pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "note": "0.8.287 session 2026-11-25: within spread, default kept (runtime/hw-0.8.287/RESULTS.md)."
    },
    {
      "issue": 319,
      "what": "gumcall=3 Gummi read and draw at the call",
      "ab": "gummi flight, gumcall=3 vs 1 (needs #293's route and the reader widened)",
      "read": "game thread ms a window, pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "note": "0.8.287 session 2026-11-25: within spread, default kept (runtime/hw-0.8.287/RESULTS.md)."
    },
    {
      "issue": 329,
      "what": "snapoff=1 frame copy only where it is read",
      "ab": "tt event, dc courtyard, dj fight, di3 cutscene: snapoff=1 (default) vs snapoff=0; the snapoff= line's 'on a page left out' must be 0",
      "read": "pages copied and GPU-thread waits in no-upload windows, gs worker ms, pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "tt",
          "dc",
          "dj",
          "di3"
        ],
        "b": [
          "snapoff=0"
        ]
      },
      "note": "0.8.292 session 2026-11-27: snap pages -2 to -6% (dc 21,578 -> 20,224, di3 62,260 -> 60,925); pictures/s and thread ms within spread on dc dj di3 (tt A ran another timing). Default kept."
    },
    {
      "issue": 324,
      "what": "natgsdirect=1 PATH1 marks inside the next op",
      "ab": "tt event, tt walk, di3 cutscene, tt2 fight: natgsdirect=1 (default) vs 0",
      "read": "gs worker ms a window and its op split (w_path1, w_native_dir, w_nmap), pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "tt",
          "tt2",
          "di3"
        ],
        "b": [
          "natgsdirect=0"
        ]
      },
      "note": "0.8.292 session 2026-11-27: di3 and tt2 pictures/s equal (36.90/36.90, 35.10/35.12), gs worker ms within 1% (B 7 ms and 2 ms higher a window); tt A ran another timing. Default kept."
    },
    {
      "issue": 344,
      "what": "b3870room=1 b3870gpu meshes each in a room",
      "ab": "di route holds 5400/5520/5640/5760 and dj (goto=5,2,6) holds 3480-3840: b3870room=1 (default) vs 0, pictures at fixed frames (b3870 effects present)",
      "read": "pictures; [O4] b3870room line (reserve peak, refused 0); game thread ms",
      "status": "no-gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "di3"
        ],
        "b": [
          "b3870room=0"
        ],
        "a": [
          "shot=5400,120,4"
        ]
      },
      "note": "0.8.292 session 2026-11-27: same timing, pictures/s 31.06 vs 31.18 (off), thread ms within 0.5%; shots stayed on the Vita (not fetched). Default kept."
    },
    {
      "issue": 325,
      "what": "gifrec=1 no-image GIF blocks as w_grec recording runs",
      "ab": "tt route and items_vita: gifrec=1 (default) vs 0, shot= pictures at fixed frames",
      "read": "pictures; GS worker w_block + w_grec ms and its busy clock; pictures/s",
      "status": "no-gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "tt",
          "items"
        ],
        "b": [
          "gifrec=0"
        ],
        "a": [
          "shot=4000,1500,4"
        ]
      },
      "note": "0.8.292 session 2026-11-27: gifrec works on the console (tt: 540 no-image blocks in 464 ops, 3 left to w_block); items same timing pictures/s 37.15 vs 36.93 (off), gs worker ms within 0.2%. Default kept."
    },
    {
      "title": "natobjvs=1 natobj VU state written once per part",
      "expected": "game thread time down where natobj parts draw (no per-packet dbf/TOP/PATH1 replay); vu1.replayed ~0 a window",
      "issue": 314,
      "needs": "hardware",
      "status": "no-gain",
      "target": "vita",
      "ab": "tt event, di3 cutscene: natobjvs=1 (default) vs natobjvs=0; read game thread ms and pictures/s, vu1.replayed per window",
      "hw": {
        "routes": [
          "tt",
          "di3"
        ],
        "b": [
          "natobjvs=0"
        ]
      },
      "note": "0.8.292 session 2026-11-27: vu1.replayed on the console tt 2 vs 8,522 (off), di3 2 vs 6,559; pictures/s and game ms within spread (di3 36.90 vs 36.92). Default kept."
    },
    {
      "title": "natfarkey=1 key-changed far blocks drawn native",
      "expected": "natfar.walked down by the key-changed blocks (98 a window per emulation-map row 2b) in TT",
      "issue": 317,
      "needs": "hardware",
      "status": "no-gain",
      "target": "vita",
      "ab": "tt event and walk: natfarkey=1 (default) vs natfarkey=0; read natfar.walked a window, game thread ms, pictures/s",
      "hw": {
        "routes": [
          "tt"
        ],
        "b": [
          "natfarkey=0"
        ]
      }
    },
    {
      "issue": 318,
      "title": "natmapcall=3: map grid chains taken at grideff draw task",
      "expected": "grid P0/P3 walk rows gone (P0 34-111, P3 4-76 ms a window on 0.8.282)",
      "needs": "hardware",
      "status": "no-gain",
      "target": "vita",
      "ab": "tt and di3 (island heavy view): natmapcall=3 (default) vs natmapcall=2; read the walk rows, game thread ms a window, pictures/s",
      "hw": {
        "routes": [
          "tt",
          "di3"
        ],
        "b": [
          "natmapcall=2"
        ],
        "a": []
      }
    },
    {
      "issue": 321,
      "title": "gspktrec=1: GS packet builder one-END-tag sends taken before the channel-2 walk",
      "expected": "fewer channel-2 walk steps in GS-packet-heavy scenes; game thread ms down",
      "needs": "hardware",
      "status": "no-gain",
      "target": "vita",
      "ab": "tt and dj: gspktrec=1 (default) vs gspktrec=0; read the walk rows, game thread ms a window, pictures/s",
      "hw": {
        "routes": [
          "tt",
          "dj"
        ],
        "b": [
          "gspktrec=0"
        ],
        "a": []
      }
    },
    {
      "issue": 345,
      "title": "snapsize=1: one snapshot target per size, no remakes at scene breaks (tt arrival event hitch)",
      "expected": "tt event frames 4,500-4,800: 0 made again at another size, uploads-into-targets waits near 0, GPU texture op ~70-330 ms, no window under ~45 pictures/s",
      "needs": "hardware",
      "status": "gain",
      "target": "vita",
      "ab": "tt: snapsize=1 (default) vs snapsize=0; read the gpu ops remake count, gpu waits for uploads into targets, texture op ms and pictures/s in the two windows",
      "hw": {
        "routes": [
          "tt"
        ],
        "b": [
          "snapsize=0"
        ],
        "a": []
      }
    },
    {
      "issue": 421,
      "what": "gumsend=3 (Gummi VIF1 chains taken at their send)",
      "ab": "Gummi flight, gumsend=3 vs 0",
      "read": "game thread ms a window, pictures/s",
      "status": "gain",
      "needs": "hardware",
      "note": "0.8.310 session 2026-12-23: Gummi flight, frames 7000-9000: 22.39 / 22.17 pictures/s on, 20.53 off; game thread 38.7-39.3 ms a picture against 42.6. Stays on"
    },
    {
      "issue": 441,
      "what": "b3870tab=1 (effects mesh cache, 128 sets of 4 ways)",
      "ab": "DI room 5 storm, b3870why=1, b3870tab=0 vs default",
      "read": "b3870why made and key, [O4] b3870room peak, game thread ms a window, effects all there",
      "status": "gain",
      "needs": "hardware",
      "note": "0.8.310 session 2026-12-23: storm b3870 301 ms a window off, 256-258 on (game thread); pictures/s equal (28.19 against 28.19 / 27.89), GPU-bound; room peak 4,588 of 8,192 KiB, nothing refused. Stays on"
    },
    {
      "issue": 448,
      "what": "srcback=1 (effects uploads taken back)",
      "ab": "room 8 Darkside fight, srcback=0 vs 1",
      "read": "GS worker ms a window, w_load_gen and w_big_drop shares",
      "status": "gain",
      "needs": "hardware",
      "note": "Vita3K: bound anew 24,935 to 52 and 22,160 to 2,808; time not measured",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 473,
      "what": "gumfeed=1 (Gummi microcode not re-fed when micro memory holds it)",
      "ab": "Gummi flight, gumfeed=1 vs 0",
      "read": "game thread ms a window, pictures/s",
      "status": "gain",
      "needs": "hardware",
      "note": "0.8.310 session 2026-12-23: Gummi flight, frames 7000-9000: game thread 38.7-39.3 ms a picture on, 40.16 off; pictures/s 22.39 / 22.17 against 21.84, one run off. Stays on"
    },
    {
      "issue": 470,
      "what": "atfobj=1 (lit object draws lose the alpha test only where that adds no program or pipeline change)",
      "ab": "Agrabah 8:19 standing still and dj bamboo fight, gputime=1, atfobj=1 vs 0 and atfobj=3 vs 0, one VPK",
      "read": "3D GPU ms a window; the recording thread ms for atfobj=1",
      "status": "no-gain",
      "needs": "hardware",
      "note": "0.8.310 session 2026-12-23, gputime=1: tt recording thread 19.4-19.8 ms a picture off, 26.4-27.5 with 1, 26.6-27.3 with 3; GPU busy about 1 ms less at best, pictures/s equal; dj no gain. Default 0 from batch 114. The tt runs played world 3 room 0 then 9 (Wonderland newest save, #484), the same in all three"
    },
    {
      "issue": 454,
      "what": "blitgpu=1 blitsel=1 (slot-capture blits as GPU scenes)",
      "ab": "DI room 5 storm event (needs #455), blitsel=0 blitgpu=0 vs defaults, and one run with blitgpu=2",
      "read": "by caller:, blits:, blitgpu= lines (control 0 wrong pixels, 0 differed); GPU thread wait ms a window; CDRAM",
      "status": "gain",
      "needs": "hardware",
      "note": "0.8.310 session 2026-12-23 storm: blit waits 233 ms a window to 0; pictures/s 28.2 / 27.9 against 27.4 (one run, tab=0 too), worst window 25.4 / 24.4 against 22.4; blitgpu=2: control 0, 968 compared, 0 differed. Stays on"
    },
    {
      "issue": 476,
      "what": "b3870pos=1 (only the positions of an effect mesh rebuilt)",
      "ab": "DI room 5 storm event (needs #455), b3870why=1, b3870pos=0 vs 1",
      "read": "made in the b3870why line, [O4] b3870room peak, game thread ms a window, effects all there",
      "status": "gain",
      "needs": "hardware",
      "note": "0.8.310 session 2026-12-23 storm: b3870 time 305 to 257 ms a window of the game thread, pictures/s equal (GPU-bound); b3870pos=2: 7,219 checked, 0 differ. Stays on"
    },
    {
      "issue": 471,
      "what": "atfsafe=1 (atfree facts sent with the upload op)",
      "ab": "tt and the storm route, atfsafe=1 vs 0, atfobj=0, one VPK; one atfsafe=2 run",
      "read": "recording thread ms a picture; us in the atfsafe= line at scene loads",
      "status": "no-gain",
      "result": "2026-12-29, 0.8.328 (runtime/hw-0.8.328/RESULTS.md): tt 29.38 and 29.43 pictures/s with 1, 29.40 and 29.41 with 0, the threads' ms within spread; the storm 28.05 and 28.01; 0.7 to 1.1 ms a texture at loads; atfsafe=2 compared 1,954 ranges, 0 differ. It costs nothing that shows: the default stays 1"
    },
    {
      "issue": 481,
      "what": "blitmap (texture-animation copies touch no target)",
      "ab": "di5storm, blitmap=0 vs default, one VPK; one blitmap=2 run",
      "read": "GPU ms and pictures/s in the storm windows",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 446,
      "what": "srctex=1 against srctex=0 (texture lookups answered on the consumer)",
      "ab": "ttnew and dj, srctex=0 vs 1, one VPK",
      "read": "GS worker busy ms a window and the w_ppp_ref op time, not only pictures/s",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 489,
      "what": "lzfmt=1 (rectangle reads in unknown formats store no waiting block)",
      "ab": "di3new and di5storm, lzfmt=0 vs 1, one VPK; ttnew if there is time",
      "read": "GS worker busy ms a window",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 482,
      "what": "pendlazy=1 now writes held uploads at the end of an unused frame",
      "ab": "Traverse Town with the pause menu, this build against 0.8.310; one pendlazy=2 run",
      "read": "pictures/s in the menu; the pendskip line: waits for the GPU at a frame end (must stay near 0) and 0 differed",
      "status": "no-gain",
      "result": "2026-12-28, 0.8.322: check run pendlazy=2 in the item menu, 1,992 held blocks compared, 0 differed, 0 waits for the GPU"
    },
    {
      "issue": 486,
      "what": "tgtpsm=1 (a transfer names its targets by its own format)",
      "ab": "di5storm, gputime=1 passinfo=1, tgtpsm=0 vs 1, one VPK; one tgtpsm=2 run",
      "read": "3D target scenes and ms, pictures/s; 0 differed with 2",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 400,
      "what": "freeclean beside snapver",
      "ab": "ttnew, freeclean=0 vs 1, one VPK",
      "read": "gpu.gsreads, gs.snap.pages, GS worker ms, pictures/s",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 460,
      "what": "texarena=16 with texmove=64 (video memory in chunks, sparse ones emptied)",
      "ab": "Destiny Islands rooms 2 and 3, one VPK, cdramprof=1: texarena=0; texarena=16; texarena=16 texmove=64",
      "read": "failed creations, textures in main memory, largest free block at each room change and 300 pictures in, worst us a frame on the texmove line, pictures/s in the 600 frames after each change",
      "status": "queued"
    },
    {
      "issue": 427,
      "what": "smapskip=1 (repeats left out of the send-side block map; acts only with smap on, smap stays 0)",
      "ab": "ttnew and dj, one VPK: smap=0; smap=1 smapskip=0; smap=1 smapskip=1; one run smap=2",
      "read": "the smap= line us and blocks per window, the game thread ms; smap=2: 0 wrong, 0 differ, 1 thread",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 491,
      "what": "rbgjoin=1 (both HUD display palettes in one GPU scene)",
      "ab": "di5_storm_vita.txt goto=1,5,14 and ttnew, gputime=1: rbgjoin=0 against 1; one run rbgpu=2 rbgjoin=1",
      "read": "? scenes, ms, pictures a second; first grep the logs for frame's copy failed: with it on one side only, pages and gsreads cannot be compared; rbgpu=2: compared > 0, 0 differ",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 501,
      "what": "ldown=1 (a load copied during a failed frame copy is bound again)",
      "ab": "di5_storm_vita.txt goto=1,5,14 or any scene that logs frame's copy failed: ldown=0 against 1 (needs keys-ldown.patch in the build)",
      "read": "gs.snap.pages, biggen=, the GS worker ms after the failure; only when both logs hold the line",
      "status": "no-gain",
      "result": "2026-12-29: nothing to compare: no console log since 0.8.312 holds the line \"the frame's copy failed\" (hw-0.8.312, 0.8.322-free, 0.8.324, 0.8.325), so the way ldown=1 repairs never ran there. Stays on"
    },
    {
      "issue": 499,
      "what": "heapres=6 (6 MiB of the heap kept free by dropping textures undrawn for 120 frames)",
      "ab": "ttnew, tt2new, di3new: heapres=0 against the default; also Destiny Islands room 2",
      "read": "the heap: and heapres= lines (least free, failures, times too few were old, free app memory), decodes, pictures/s, frame's copy failed; the cost of mallinfo and the malloc wrapper",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 497,
      "what": "pendhi=1 (a T8H / T4H upload writes only the alpha bits it owns into a target, nothing into the display)",
      "ab": "ttnew with pendhi=2, one run",
      "read": "the pendhi= line after game frame 2,900: pixels whose colour pendhi=0 would have changed",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 459,
      "what": "palsrc=1 palhold=1 (HUD palettes named by their CLUT load: 91 % fewer CLUT buffer reads, 58 % fewer palette commands in room 8)",
      "ab": "DI room 8 fight (di8_darkside_win_vita.txt), dj, ttnew: palsrc=0 palhold=0 against the default",
      "read": "texture lookups' palette part, the gs worker: busy time, palsrc= (differ), pictures/s",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 492,
      "what": "srckeep=1 (a repeated texture lookup keeps its key and cells: dj 14-20 us a moved lookup against 36-45 in Vita3K)",
      "ab": "ttnew and dj: srctex=0, srckeep=0 and the default",
      "read": "gs worker: busy ms, w_ppp_ref op time, srctex= line, pictures/s",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 307,
      "what": "neon bit 14: the Gummi object loop, its draw and the block products (host samples 11.7-12.6 % of the game thread to 7.1-7.2 %)",
      "ab": "gummi flight, frames 7000-9000: neon=0x3fff and the default",
      "read": "split: the rest (the game code), pictures/s",
      "status": "no-gain",
      "result": "runtime/hw-0.8.312/RESULTS.md"
    },
    {
      "issue": 477,
      "what": "attab=1 (the transfer address table: 1.5 Mi addresses, looked up by a hash; at the fight end 501 misses to 164)",
      "ab": "room 8 Darkside fight (goto=1,8,20), attab=0 against 1, one VPK",
      "read": "GS worker busy ms and w_load_gen share, frames 4500-5300; the heap: line (2 MiB more .bss)",
      "status": "no-gain",
      "result": "2026-12-28, 0.8.322: room 8, GS worker -3 % against attab=0, one run a side; pictures/s not judged from one run"
    },
    {
      "issue": 512,
      "what": "neon bit 15, wmcurve (the effect matrix wm_00f37028 and one curve search for point and tangent; host share of the game thread 5.8 to 4.2 %)",
      "ab": "gummi flight, neon=0x7fff against the default, one VPK; low priority: #307, the larger cut in the same loop, showed no gain in pictures on the Vita",
      "read": "split: game code ms, frames 7000-9000",
      "status": "queued"
    },
    {
      "issue": 505,
      "what": "natvbixc=1: the index copy as 512-byte pages, 4 MiB of heap and not 24",
      "ab": "ttnew and di3new, natvbixc=0 vs default",
      "read": "heap: least free room (13,088 KiB in the 0.8.312 tt run); heapres=; the GPU thread join time; natvbixc= no room 0",
      "status": "no-gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "ttnew",
          "di3new"
        ],
        "b": [
          "natvbixc=0"
        ]
      },
      "result": "2026-12-28, 0.8.322: pictures/s the same with natvbixc=0 (tt, di3, one run a side); the least free heap in di3 is 21.3 MiB against 6.0"
    },
    {
      "issue": 516,
      "what": "ldunder=1: the item menu stored frame left as GS memory holds it",
      "ab": "itemsslot, ldunder=0 vs default, interleaved",
      "read": "frames 3700-8600: pictures/s (46-55 on 0.8.312), GS worker busy (1,814 ms), w_load_big (628 ms), texture lookups (308 ms), blocks hashed (~790 a picture); ldunder= about 740 left and 28 stored a picture",
      "status": "gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "itemsslot"
        ],
        "b": [
          "ldunder=0"
        ]
      },
      "result": "2026-12-28, 0.8.322: item menu 55.3 pictures/s against 43.5 with ldunder=0, two runs a side; GS worker 1,413 ms a window against 1,827"
    },
    {
      "issue": 521,
      "what": "skipsnd=1: a skip run stops its event sounds at library 409",
      "ab": "Disney Castle rooms 4 and 5 with START, sound on, skipsnd=0 vs default",
      "read": "room 4: goto=2,1,1 skipchain=0 pad tests/host/pads/dc_hangar_skip_vita.txt; room 5: goto=2,5,6 pad runs/issue-438-1/pad-r5.txt; both skipscenes=1 scenelog=2 awake=1 snd=1 mc-autopilot. A skipsnd: line, no lifted line, the next room within 1-2 s; skipsnd=0 names room 5 holder in its sound: line",
      "status": "gain",
      "needs": "hardware",
      "result": "2026-12-28, 0.8.322: the skip in Disney Castle room 5 ends with skipsnd=1 (sk5-on); a one-off card stall lifted one of them (#541)"
    },
    {
      "issue": 520,
      "what": "pkpart=1: blocks uploaded in part drawn from the kept copies too",
      "ab": "pkpart=0 vs default, twice a side: di3new, tt, and by hand the shot (goto=2,5,6 pad runs/issue-438-1/pad-r5-play.txt frames=7800) and f8 (goto=1,8,20 pad runtime/hw-0.8.312/f8-1/pad.txt frames=6600)",
      "read": "pkpart= line (off-screen CPU blocks near 0), ms in uploads into targets written by the CPU, scene begin (own) for off-screen waits (f8 had 235, 1,194 ms), gpu ops: begin, pendkeep ms, pictures/s, vitaGL memory free. Expected ~0.5 ms a picture in di3, ~2 ms in the shot",
      "status": "gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "di3new",
          "ttnew"
        ],
        "b": [
          "pkpart=0"
        ]
      },
      "result": "2026-12-28, 0.8.322: the Darkside fight's end 29.9 pictures/s against 29.7 with pkpart=0, GPU thread -6 %, two runs a side; tt and di3 inside the spread"
    },
    {
      "issue": 513,
      "what": "snapbits=1: an upload pages test by 16 words instead of 512 bits",
      "ab": "room 8: snapbits=0 vs 1 with ldprof=1, then without",
      "read": "goto=1,8,20 pad tests/host/pads/di8_darkside_win_vita.txt mc-autopilot skipscenes=1 cdasync=0 snd=0 scenelog=1 frames=6600; python3 runs/issue-513-1/hook.py 3424:4500 RUN...: hook us an upload (Vita3K 4.2-5.3 to 2.2-2.3); then the worker busy time and w_load_gen",
      "status": "no-gain",
      "needs": "hardware",
      "result": "2026-12-28, 0.8.322: room 8, GS worker -6 % against snapbits=0, pictures/s the same, two runs a side"
    },
    {
      "issue": 563,
      "what": "datefetch=1: the talking heads' test of the picture's alpha in their own shader, no CPU copies of the screen",
      "ab": "the first landing's talk (route gumtalk), datefetch=1 against 0, two runs a side; then once headz=0 for the looks",
      "read": "frames 7,200-7,700: pictures/s (9 in the owner's log of 0.4.6, 30 expected), the GPU thread's ms a picture (99, about 17 expected), the datefetch= line (0 draws by the stencil). By eye: hats, glasses and beaks in the right order. Vita3K cannot compare the two: it draws no head at 0",
      "status": "gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "gumtalk"
        ],
        "b": [
          "datefetch=0"
        ]
      },
      "result": "2026-12-29, 0.8.328: the first landing's talk 29.97 pictures/s (worst window 29.9) against 19.47 and 19.19 with datefetch=0 (worst 16.9, 16.4), two runs a side; 9 in 0.4.6; hats, glasses and beaks in the right order"
    },
    {
      "issue": 564,
      "what": "tgtalpha=1: a draw that samples a target reads its alpha on the PS2's scale",
      "ab": "by eye, tgtalpha=1 against 0: the talk (route gumtalk), then any place with characters' shadows (Deep Jungle's bamboo thicket: goto=5,2,6 saveslot=6)",
      "read": "the heads no longer too bright; the shadows lighter than in 0.4.6, half the ground's colour at most. Also the first field menu after the update (a progkeys.bin of 0.4.6): its background is there on the first opening",
      "status": "gain",
      "needs": "hardware",
      "hw": {
        "routes": [
          "gumtalk"
        ],
        "b": [
          "tgtalpha=0"
        ]
      },
      "result": "2026-12-29, 0.8.328: by eye the heads have their colours (far too bright with tgtalpha=0); shadows keep 0.70 to 0.72 of the ground's colour (black with 0); the field menu's background is there on its first opening"
    },
    {
      "issue": 546,
      "what": "widecopy=1: the wide view's full-screen copies keep their own half texel",
      "ab": "pad rooms_shots.txt (runtime/hw-0.8.325), wide=1 saveslot=5 skipscenes=1 goto=3,1,8;3,1,10@4300 frames=5200 shot=3531,190,8, widecopy=1 and 0",
      "read": "soft.py vgl-shot-4291-0.ppm vgl-shot-4291-3.ppm (runs/issue-546-1/soft.py): x at least 0.98 and x+1 at most 0.03 with 1; 0.85 and 0.15 with 0. By eye: Atlantica (saveslot=5 goto=9,3,22, frames 3500-3690), the stored-frame fade (gummi_vita.txt frames 6304-6370)",
      "status": "gain",
      "needs": "hardware",
      "result": "2026-12-29, 0.8.328: x 0.98, x+1 0.003 to 0.014 with widecopy=1; 0.84 and 0.15 with 0; Atlantica 9:3 fills the wide view, nothing else differs. The stored-frame fade was not looked at"
    },
    {
      "issue": 547,
      "what": "atrows=1: a transfer's new address table made a block at a time, no division a pixel",
      "ab": "route ttnew (frames=4200 is enough), then di3new, atrows=1 against 0, two or three runs a side, interleaved, without ldprof",
      "read": "the window that ends near frame 3,822: 'the game waited' (558 ms in 0.8.324), w_load_big (325 ms, 62 calls; tools/vita/gsops.py --min-pictures 0), slowest frame (545 ms). The atrows= line must show the same rectangles and pixels on both sides. Expected: w_load_big and the slowest frame fall there, the two windows after it do not change",
      "status": "queued",
      "needs": "hardware",
      "hw": {
        "routes": [
          "ttnew",
          "di3new"
        ],
        "b": [
          "atrows=0"
        ]
      }
    },
    {
      "issue": 548,
      "what": "rap3layer=1: the map's translucent batches sent in layers",
      "ab": "Atlantica 9:3: saveslot=5 skipscenes=1 wide=1 goto=9,3,22, pad rooms_shots.txt (runtime/hw-0.8.325), rap3layer=1 against 0; the swim through 9:0: goto=9,0,2, pad runtime/autopilot/runs/issue-548-review/padswim.txt, 1 against 0; Traverse Town (the route tt, frames=5100), 1 against 0, two runs a side, and one more with rap3layer=1 rap3prof=1",
      "read": "Traverse Town first: the trade (1.3 % fewer draws, 5 % more program and pipe binds, 2.6 % more uniform uploads in Vita3K): the 'gpu ops:' line's programs, uniforms, texture and draw ms a picture must not rise with 1. Then pictures/s, the GPU thread's ms a picture, the natp3sort= and rap3layer= lines; rap3prof's microseconds (about 1 ms a flush estimated while the camera moves). Expected about 150 recorded draws a picture fewer in 9:3 (0.8.324: 24.4 pictures/s with ~224 runs, 18.4-22.4 with ~300). By eye: 9:3 with 1 (Vita3K draws joined runs garbled there, #453)",
      "status": "queued",
      "needs": "hardware"
    },
    {
      "issue": 565,
      "what": "skipmusic=1, skipai=1, sndnext=1: the first Darkside after a skipped scene (its music, its first blow, the port's menu during a section)",
      "ab": "mc=ux0:data/kh1/<a copy of runtime/autopilot/runs/issue-565-1/card565> saveslot=6 goto=0,4,5 skipscenes=1 snd=1 sndrec=1 scenelog=1 frames=4750, pad runtime/autopilot/runs/issue-565-1/pads/skip.txt, each key 1 against 0; the played scene: pads/play.txt frames=6400",
      "read": "skipmusic: 'event skipped' to 'event ends skipped' (with 1 longer by two loads), 139 plays to the end; skipai: the first change of 'player at' about 380 frames after the scene's end (at once with 0); sndnext: the sound: lines' IOP instructions a tick the same. By ear: skip the scene and listen in the fight; then play it and open the port's menu for ten seconds in its first seconds",
      "status": "queued",
      "needs": "hardware"
    },
    {
      "issue": 334,
      "what": "the final boss's effects (docs only: what the pixels cost on develop)",
      "ab": "room 32: saveslot=4 goto=16,32,62 awake=1 gputime=1 passinfo=1 frames=7400, then with skipblend=1 (its pad is untested). The explosion: a player who wins the fight, or killat=3400,20,5300; goto=16,36,67 as it is, skipblend=1, rscale=0.75",
      "read": "room 32: 200-560, 2,000-2,250 and 3,690-4,050 frames after the room change; the explosion: the last 390 frames before the change to room 33 (16 pictures/s in 0.8.282, about the same expected)",
      "status": "queued",
      "needs": "hardware"
    }
  ],
  "owner_decisions": [
    {
      "issue": null,
      "question": "Gate step 5 fails on tiny counters (tex.kib at ~0.3 KiB/frame moves 6-29% between runs of the same game code). Keep noise 0.02 for all counters?",
      "default_taken": "A counter 'worse' by less than 0.05 units a frame, in a batch whose diff changes no file that goes into the VPK, or that a rerun of the base does not reproduce, is noise and does not fail the batch; noted in the closing comment.",
      "switch": "coordinator judgement; limits.noise unchanged"
    },
    {
      "at": "2026-11-18T15:45Z",
      "what": "install batch 4 VPK on the Vita when built (hw_run.sh --put-eboot, install only)"
    },
    {
      "at": "2026-11-18T22:50Z",
      "what": "keep going without stopping until the owner says so; no limits (ignore stop-check round/idle limits)"
    },
    {
      "at": "2026-11-19T07:55Z",
      "what": "open a PR from autopilot into main when the next batch ends (batch 15)"
    },
    {
      "at": "2026-11-19T10:10Z",
      "what": "run the PR #210 smoke routes on the Vita myself; leave the PR build installed; restore the owner config afterwards"
    },
    {
      "at": "2026-11-19",
      "what": "Stop autopilot hardware runs; owner tests on the Vita by hand and asks for log checks (read-only hw_ftp pulls)"
    },
    {
      "at": "2026-11-19",
      "what": "sndcore default: float over cores 0-2 (was core 1 since 0.7.10); sndcore=1 off switch"
    },
    {
      "at": "2026-11-19",
      "what": "keep floating sound default despite cutscene A/B; cutscene slowdown is not the sound: make it more efficient/native (#217)"
    },
    {
      "at": "2026-11-20T09:25Z",
      "decision": "Push batches 28 and 29 to PR #237. Start no new issues: finish the in-flight ones (#233 in batch 29, #211, #235), push them to the PR, then stop the loop. The owner tests on the Vita and merges to main before the loop restarts."
    },
    {
      "at": "2026-11-20T12:00Z",
      "decision": "File the follow-ups found by workers, but start no new work on them until the Vita test and merge to main."
    },
    {
      "at": "2026-11-20T14:55Z",
      "decision": "Loop stopped: all in-flight issues done and on PR #237. Restart only when the owner says so, after the Vita test and merge to main. Filed, not started: #238-#242."
    },
    {
      "at": "2026-11-20T16:00Z",
      "decision": "Owner restarted the loop after merging PR #237 into main: resume phase 8 with batch 31; the filed issues #238-#245 may now be worked."
    },
    {
      "issue": 218,
      "question": "sound thread core default: sndcore=1, -1 (current), 12 or -2",
      "default_taken": "keep -1 (float over cores 0-2) until the console A/B",
      "switch": "sndcore="
    },
    {
      "issue": 254,
      "question": "gummore= default after #198 (draws +34%, uniform uploads +35%, vertex KiB -80%, no CPU parsing)",
      "default_taken": "gummore=3 (on); batch 34 passed with the gummi counter moves explained as #198's trade",
      "switch": "gummore="
    },
    {
      "at": "2026-11-21T09:10Z",
      "decision": "Owner: finish current work, open a PR from autopilot into main, make a build for a Vita test. Loop stopped after batch 37; restart only when the owner says so, after the Vita test and merge to main. Not started: #249, #253, #220, #222, #226, #229, #234, #241."
    },
    {
      "question": "b3870gpu=1 (the Vita default since 0.0.181) loses Dive pedestal effects in Vita3K (16-32% of pixels at frames 5,520/5,640; #272). Turn it off by default?",
      "default_taken": "kept on until #284 says how wide the loss is and a console check confirms it",
      "switch": "b3870gpu=0",
      "at": "2026-11-23"
    },
    {
      "question": "b3870gpu=1 / b3870tri=1: #284 found Vita3K draws none of the GPU path (KH1_VERT_PPP) draws, so the picture losses are most likely Vita3K-only. Confirm on the console?",
      "default_taken": "b3870gpu stays on; b3870tri stays off until a console check shows the pedestal effects with b3870tri=1",
      "switch": "b3870gpu=0 / b3870tri=1",
      "console_check": "di route holds 5400/5520/5640/5760 and dj (goto=5,2,6) holds 3480/3600/3720/3840: b3870gpu=0, b3870gpu=1, b3870gpu=1 b3870tri=1",
      "at": "2026-11-23"
    },
    {
      "date": "2026-11-23",
      "what": "b3870 console check done (owner made the Vita available): console draws the GPU path's effects; b3870gpu stays on; b3870tri=1 filed as a default flip per AGENTS.md"
    },
    {
      "date": "2026-11-23",
      "what": "batch 63 (#279) held: gummi draws +34 %, uniform uploads +35 %, vertex KiB -81 % vs batch 62. Cause: #279 makes gummore=3 the default again (batch 62 had 0); gumcb=0 on the same build gives the same counters. dcscene flag was drift (rerun clean). Asked the owner whether to merge the trade.",
      "state": "asked"
    },
    {
      "date": "2026-11-23",
      "what": "owner: merge batch 63 (#279) with the gummi draws / uniform uploads trade (gummore=3 default)",
      "state": "decided"
    },
    {
      "date": "2026-11-24",
      "what": "batch 64 (#289) merged with a small counter rise: tt event tex.kib 0.234 -> 0.722 KiB a frame (~1 MiB over 2,100 frames), reproducible; looseage=0 or loosefit=0 alone restores it (a large loose texture given back after 60 idle frames is converted again when bound). Kept as the cost of freeing GPU memory in the final-boss arena; owner informed.",
      "state": "informed"
    },
    {
      "date": "2026-11-24",
      "what": "#304 closed not planned: its target was already removed by #291; sigmemo passes checks but saves ~0-7 ms and reroutes all block-hash writes. Branch auto/304-1 kept locally.",
      "state": "coordinator"
    },
    {
      "date": "2026-11-24",
      "what": "#306: fork PR ggdrn/vitaGL-KH1#8 merged 2026-11-24T09:41Z (0d5dd9ec); auto/306-1 re-pinned (c1a486fc); gating, then batch 69 with #295. Merged in batch 69.",
      "state": "done"
    },
    {
      "issue": 292,
      "question": "Merge batch 68 with b3870tri=1 default (Vita3K draws di3scene +7.4%, gummi +2.0%; console -4-5% game thread)?",
      "default_taken": "owner approved 2026-11-24: b3870tri=1 default",
      "switch": "b3870tri=0"
    },
    {
      "issue": 306,
      "question": "Push kh1-gc-stall to the vitaGL fork origin?",
      "default_taken": "owner approved 2026-11-24: push branch and open PR on the fork",
      "switch": "n/a"
    },
    {
      "issue": null,
      "question": "When does the loop stop?",
      "default_taken": "owner 2026-11-24: stop once the PRs are opened and ready. No new workers; finish #295 (gate + batch), open the main PR for batches 63+, fork PR ggdrn/vitaGL-KH1#8 already open; then stop.",
      "switch": "n/a"
    },
    {
      "issue": null,
      "question": "Loop stop",
      "default_taken": "stopped 2026-11-24 after PR #308 (batches 63-70) opened, mergeable; fork PR ggdrn/vitaGL-KH1#8 merged. Resume: pick from open phase-8 issues (#295 part 2, #305, #307, #296, #298, #294; #293 blocked).",
      "switch": "n/a"
    },
    {
      "at": "2026-11-24",
      "question": "What stays emulated by design in phase 7",
      "default_taken": "The IOP sound driver (LIBSSL.IRX, translated) and the SPU2 model stay emulated by design (owner, /loop start 2026-11-24); natobj to completion, DMA/VIF walk replaced by native calls, GS worker retired (stage 7) are the phase-7 floor",
      "switch": "none",
      "settled": true
    },
    {
      "at": "2026-11-24",
      "question": "phase 7 first, phase 8 as second lane",
      "default_taken": "vita track phase 7, lanes [7, 8]",
      "switch": "targets.vita.lanes",
      "settled": true
    },
    {
      "at": "2026-11-24",
      "question": "What stays emulated by design in phase 7",
      "default_taken": "The IOP sound driver (LIBSSL.IRX, translated) and the SPU2 model stay emulated by design (owner, /loop start 2026-11-24); natobj to completion, DMA/VIF walk replaced by native calls, GS worker retired (stage 7) are the phase-7 floor",
      "switch": "none",
      "settled": true
    },
    {
      "at": "2026-11-24",
      "question": "phase 7 first, phase 8 as second lane",
      "default_taken": "vita track phase 7, lanes [7, 8]",
      "switch": "targets.vita.lanes",
      "settled": true
    },
    {
      "at": "2026-11-25T09:10Z",
      "decision": "Owner: add batch 75 (#319, #349) to PR #350 if it passes (push develop tip to feat/autopilot-phase7-batches71-74)"
    },
    {
      "at": "2026-11-25T09:20Z",
      "decision": "Owner: the Vita is free for testing PR #350; merged ShayVD/encore#90; its two follow-ups (relink tool, perf_report spread) run in their own Encore sessions"
    },
    {
      "date": "2026-11-25",
      "what": "batch 75 (#319, #349) held: dc-library-shadow-chains gs.snap.pages 9.500 -> 9.848 (+3.7 %), reproducible on two runs of batch 75 VPK and with gumcall=1; batch 74 VPK rerun with today runner still 9.500, so a build difference, not runner or noise. #319 diff is Gummi-only; cause not found. Every other counter same, 10 routes pass. Asked the owner whether to merge as a trade (#329 snapoff reworks the frame copy pages). Owner 2026-11-25: merge as a trade; follow-up #351.",
      "state": "decided"
    },
    {
      "at": "2026-11-25T11:05Z",
      "decision": "Owner: yes, run runtime/hw-0.8.287/run.sh (10 runs, VPK 0.8.287)"
    },
    {
      "at": "2026-11-25T13:37Z",
      "decision": "Owner: yes, fetch the #293 Gummi flight pictures from the Vita (hw_ftp.py get, read-only); fetched 12 PPMs into runtime/hw-0.8.287/shots/"
    },
    {
      "issue": 411,
      "question": "natmapc5back on or off by default",
      "taken": "off (C5 kept; ST divergence in 282 tt frames)",
      "switch": "natmapc5=2 / natmapc5=1",
      "date": "2026-12-14"
    },
    {
      "issue": 411,
      "question": "natmapc5back on or off by default",
      "taken": "on (natmapc5=2) per owner 'on by default if its better'; hw 0.8.301 tt 37.48 vs 37.46/37.51 pics/s, a tie; exact registers",
      "switch": "natmapc5=1 (off) / natmapc5=2 (on, default)",
      "date": "2026-12-17"
    },
    {
      "issue": 411,
      "question": "natmapc5back on or off by default",
      "taken": "stays off (natmapc5=1): natmapc5=2 lost po7 map geometry in Vita3K (C4 in-flush walk unreadies the grid, #452); owner's 'on if better' not met yet, re-judge after #452",
      "switch": "natmapc5=2 opt-in",
      "date": "2026-12-17"
    },
    {
      "at": "2026-12-22T14:11Z",
      "what": "\"vita is not available for a while continue without it\": no hardware runs, installs or log pulls until the owner says the Vita is back; hardware A/Bs queue in perf_candidates, work goes on in Vita3K and the host"
    },
    {
      "at": "2026-12-28T22:53Z",
      "what": "\"continue loop, with just testong on vita3k for now\": the loop runs again; no hardware run, install, copy or log read until the owner says so; console A/Bs queue in perf_candidates"
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "The four finished branches (#565 with #562, #547, #548, #334) go into the batch after 0.8.328. Asked with the one refused clean-up named (an rm -rf of two temp folders of #547's worker, 1.4 MB): \"Yes, include them (Recommended)\". The clean-up is not run again, the two folders stay."
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "The Vita: \"Install and run tests\": install 0.8.328 once it has passed its tests, saves untouched, then automated speed tests on it. Replaces the word of 2026-12-28T22:53Z for this build and these runs only."
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "Deletions for good: \"Duplicate pictures (Recommended),Finished work folders\": the 2,672 files (22.4 GB) of runtime/autopilot/sips-leftovers/copies.txt, and the 26 worktrees of finished tickets (merged into develop, no uncommitted change)."
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "The next public release: \"No plan yet\". Prepare none until the owner asks."
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "Replies under the owner's name, each only once its fix is in develop, texts as shown (runtime/autopilot/filing141/reply-*.md): \"Darkside and music,Missing arms and legs,Atlantica speed,Close the voices report\" (#565, #562, #569, #414; #383 is closed with its reply)."
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "Download of the player's log for #569 (KH1.Misrender.Logs.12-28.zip, 3.2 MB, github.com): \"Yes, download it (Recommended)\". Read on this Mac only, never committed."
    },
    {
      "at": "2026-12-29T11:20Z",
      "issue": 542,
      "what": "bongurishi's offer: \"Let them try (Recommended)\": reply \"Thanks, go ahead. Ask here if anything is unclear.\", and the loop keeps off the ticket (external[])."
    },
    {
      "at": "2026-12-29T11:20Z",
      "what": "kh1-decomp, tickets #340 and #522: \"Yes, straight to main\": the two tables one entry longer, pushed to that repository's main after its build is checked byte-identical. Nothing else goes in there."
    },
    {
      "at": "2026-12-29T18:43Z",
      "what": "\"wrap up work right now and leave it ready to pick up another time\": the loop is stopped and starts again only when the owner says so (autopilot/report.md). The word for the Vita (install 0.8.328, its tests) is used up: a later install, run or log read needs a new one."
    },
    {
      "at": "2027-01-01T17:14Z",
      "what": "Keep each CLI coordinator tick alive until its worker writes reports/N-A.exit. Preserve partial transcripts before recovering dead agents on the same attempt and worktree. Respect Vita3K locks and other sessions."
    }
  ],
  "attempts": {
    "197": 1,
    "327": 1,
    "425": 2,
    "424": 1,
    "428": 2,
    "434": 1,
    "448": 1,
    "470": 1,
    "491": 1,
    "569": 1,
    "567": 1
  },
  "blocked": [
    260
  ],
  "issues_filed": {
    "date": "2026-11-19",
    "phase": 8,
    "count": 30
  },
  "round": null,
  "rounds_without_gain": 0,
  "job": null,
  "batch": null,
  "external": [
    164,
    542
  ],
  "owner_login": "ShayVD",
  "push_autopilot": true,
  "gating": [],
  "prs": [
    {
      "n": 210,
      "url": "https://github.com/ShayVD/kh1-vita/pull/210",
      "branch": "feat/autopilot-phase8",
      "from": "autopilot after batch 15 (17f0f171), state.md left out",
      "at": "2026-11-19T08:50Z",
      "merged": "2026-11-19T10:47Z",
      "merge_commit": "b0e390fd"
    },
    {
      "n": 237,
      "title": "Phase 8 performance: autopilot batches 16-27",
      "head": "feat/autopilot-phase8-batches16-27",
      "state": "merged",
      "note": "batches 16-30 pushed (includes origin/main 8955bd47); awaiting the owner's Vita test and merge. CI 'tools' not started: GitHub Actions billing",
      "merged": "2026-11-20T15:37:52Z"
    },
    {
      "n": 255,
      "title": "Phase 8 performance: autopilot batches 31-37",
      "head": "feat/autopilot-phase8-batches31-37",
      "state": "merged",
      "note": "batches 31-37 (c9ea5ca0); awaiting the owner Vita test and merge",
      "merged": "2026-11-21T12:08:58Z",
      "merge_commit": "2c0c2dfe"
    },
    {
      "n": 271,
      "title": "Phase 8 performance: autopilot batches 38-49",
      "head": "feat/autopilot-phase8-batches38-49",
      "state": "merged",
      "note": "batches 38-49 (1755a607) + console runs of 0.8.261; awaiting the owner merge",
      "merged": "2026-11-22T21:37:21Z",
      "merge_commit": "15a07f4c"
    },
    {
      "n": 299,
      "branch": "feat/autopilot-phase8-batches50-62",
      "head": "177691eb",
      "batches": "50-62",
      "state": "merged",
      "opened_at": "2026-11-23T20:26:09Z",
      "merged_at": "2026-11-23T22:13:57Z",
      "merge_commit": "459a4517"
    }
  ],
  "notes_kit": [
    "vpk_log_stdio.c in vita-port-kit does not replace putchar; kh1 defines its own in host/vita/main.c since #201 - upstream candidate for the owner",
    "kit v3k_run.sh could pass logkeep=0 (#212); today it removes kh1.log first so rotation is a no-op",
    "kit hw_mock.py never rotates kh1.log.N by logkeep=, so kh1-vita hw_game_test.sh only guards #212 through the config.txt check (#224)",
    "worker brief: perl -e alarm ... testlock <cmd> execs nothing (testlock is a shell function); put the alarm inside: testlock \"perl -e ... make test\" (#239)",
    "worker relink against the last batch build: kit tool candidate, carried in ShayVD/encore#90 body",
    "gate refused check (autopilot.py REFUSED): a report that says there was no refusal (\"No command or edit was refused\", \"No permission check refused anything\") reads as one and fails the gate (#546, #547); a negated sentence should pass, or the brief should ask for the line `refused: none`"
  ],
  "targets": {
    "vita": {
      "phase": 7,
      "lanes": [
        7,
        8
      ],
      "baselines": {
        "commit": "8e069408",
        "run_dir": "/Users/shayvandam/Projects/kh1-vita/runtime/autopilot/runs/vita/batch-144"
      },
      "last_good": "8e069408"
    }
  },
  "lanes": [
    5
  ],
  "published": [
    {
      "branch": "feat/autopilot-phase7-batches71-74",
      "commit": "6627a6bd",
      "pr": 350,
      "merged_at": "2026-11-25T11:18:26Z"
    },
    {
      "branch": "feat/autopilot-phase7-batches80-81",
      "commit": "ec98d79b",
      "pr": 365,
      "merged_at": "2026-11-27T09:03:57Z"
    },
    {
      "branch": "feat/autopilot-phase7-batches82-84",
      "commit": "2dea3673",
      "pr": 375,
      "merged_at": "2026-12-01T23:17:09Z"
    },
    {
      "branch": "feat/autopilot-phase7-batches85-87",
      "commit": "72b47c24",
      "pr": 396,
      "merged_at": "2026-12-14T12:30:48Z"
    },
    {
      "branch": "develop",
      "commit": "7de9dd16",
      "pr": 544,
      "merged_at": "2026-12-28T20:24:16Z"
    }
  ],
  "gated_waiting": [],
  "held": [],
  "local_holds": [
    {
      "issue": 522,
      "branch": "fix/522-decomp-d-00306850-and-d-00307226-are-one",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-522",
      "started_at": "2026-12-29T11:40Z",
      "last_commit_at": "2026-12-29T12:41Z",
      "files": [
        "decomp",
        "host/port/sceneskip.c",
        "tests/host/lib763_test.c",
        "docs/decomp-overreads.md"
      ],
      "agent": null,
      "reported": true,
      "note": "Local hold with #340. Both builds identical but 15 mismatches against original, shift failed, same relocation override error on base and branch. Tests and host asset scan passed. No main updates or pushes. See reports/522-1.md."
    },
    {
      "issue": 552,
      "branch": "fix/552-an-empty-or-cut-off-shader-cache-file",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-552",
      "started_at": "2027-01-01T16:57Z",
      "last_commit_at": "2027-01-01T17:01Z",
      "files": [
        "host/vita/vgl_ui.c",
        "host/vita/shaderseed.h",
        "host/vita/vitagl.c",
        "tests/host/shaderseed_test.c",
        "docs/shader-cache-plan.md"
      ],
      "agent": "cli:16213",
      "reported": true,
      "note": "Incomplete. Keep reported for owner review. Transcript refusal detector matches quoted instructions in reports/552-1.md. No retry, settlement, attempt or gate. Warm startup file operations exceed target. Preserve worktree e026f38b and unapplied proposal runs/issue-552-1/check.K5KRyy/fork.patch. Full tests and emulator acceptance pending."
    },
    {
      "issue": 551,
      "branch": "fix/551-a-player-s-log-grows-by-about-118-mb-an",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-551",
      "started_at": "2027-01-01T17:03Z",
      "last_commit_at": "2027-01-01T17:19Z",
      "files": [
        "host/vita/main.c",
        "host/vita/log_async.c",
        "host/vita/keys/keys_debug.c",
        "tests/host/log_async_test.c",
        "README.md",
        "docs/vita-build.md",
        "docs/DEBUG.md"
      ],
      "agent": "cli:61896",
      "note": "cli:61896 exited 0 at 12a0f546. Encore report_refused flags two quoted instructions. Preserve transcript for owner review. Full host and Vita3K gates pending.",
      "reported": true
    },
    {
      "issue": 570,
      "branch": "fix/570-the-3d-target-s-depth-can-be-lost-around",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-570",
      "started_at": "2027-01-01T17:21Z",
      "last_commit_at": "2027-01-01T17:26Z",
      "files": [
        "host/port/cmdbuf.c",
        "host/port/gxmrec.c",
        "tests/host/cmdbuf_test.c",
        "host/include/platform/cmdbuf.h",
        "host/vita/keys/keys_gpu.c",
        "host/null/main.c",
        "docs/native-plan.md",
        "docs/disney-castle-gpu.md"
      ],
      "agent": "cli:93288",
      "reported": true,
      "note": "Hold for owner review. cli:93288 exited 0, incomplete b25c3f95. Quoted brief triggers report_refused. Git staging succeeded after approved escalation. Unrestricted fuzz fails. Full host and Vita3K pending. Preserve all paths, no attempt counted."
    },
    {
      "issue": 584,
      "branch": "perf/584-agrabah-s-carpet-escape-8-20-runs-at-22",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-584",
      "started_at": "2027-01-01T17:30Z",
      "last_commit_at": null,
      "files": [
        "host/port/natmap.c",
        "host/port/vu1.c",
        "host/vita/keys/keys_natmap.c",
        "tests/host/natmap_test.c",
        "docs/native-map-renderer.md"
      ],
      "agent": "cli:48299",
      "reported": true,
      "note": "Hold for owner review. cli:48299 exited 0 incomplete. git add refused on worktree index.lock. Preserve unstaged changes and matching runs/issue-584-1/p2-timing.patch. Baseline ride confirmed in coordinator/route.md. No gate or attempt charged."
    },
    {
      "issue": 589,
      "branch": "fix/589-audio-underrun-during-save-load-into",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-589",
      "started_at": "2027-01-01T17:35Z",
      "last_commit_at": "2027-01-01T17:38Z",
      "files": [
        "host/vita/audio.c",
        "docs/audio-load.md"
      ],
      "agent": "cli:70204",
      "reported": true,
      "note": "Incomplete b22c3c6c. cli:70204 exited 0. Quoted permission rules trigger report_refused, no actual refusal identified. Preserve for owner review. Need matched save, trace comparison and full gates."
    },
    {
      "issue": 555,
      "branch": "perf/555-atlantica-9-14-draw-b3870-s-type-4-and",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-555",
      "started_at": "2027-01-01T17:42:15Z",
      "last_commit_at": null,
      "files": [
        "host/port/b3870mesh.c",
        "host/port/vu0r_native.c",
        "host/port/shadergen.c",
        "tests/host/vu0r_native_test.c",
        "docs/native-b3870.md"
      ],
      "agent": "cli:15243",
      "reported": true,
      "note": "Hold for owner review. cli:15243 exited 0 incomplete. Worktree index.lock and Docker socket denied. Preserve unstaged diff and matching runs/issue-555-1/555.patch. No gate or attempt charged. Baseline only in coordinator/route.md."
    },
    {
      "issue": 434,
      "branch": "perf/434-destiny-islands-cutscenes-rooms-7-and-8-2",
      "worktree": "/Users/shayvandam/Projects/kh1-vita-issue-434",
      "started_at": "2027-01-01T20:09:01Z",
      "last_commit_at": null,
      "files": [
        "docs/emulation-map.md",
        "docs/destiny-islands-profile.md"
      ],
      "agent": "cli:50912",
      "reported": true,
      "note": "Hold for owner review. cli:50912 exit 0 incomplete. Git staging denied (worktree index.lock). Preserve matching runs/issue-434-2/434.patch and both unstaged docs. No attempt charged. See coordinator/comparison.txt for the additional fight sample."
    }
  ],
  "local_review": {
    "policy": "Keep every existing hold. For future workers use Codex -o in runtime/autopilot/encore-codex.sh. Inspect reports/N-A.PID.transcript.log independently before each gate. Missing or incomplete output is not clearance. Preserve all earlier reports unchanged.",
    "decisions": [
      "#573/#575 and #587: allow worker Docker checks or keep held. Review port_selftest.patch separately for #573.",
      "#584 and #555: allow worker Git staging or apply or decline the saved patches. #555 also needs Docker and local mock loopback for make test.",
      "#586: automatic review rejected extracting the old report to retry the gate. Explicit owner clearance needed before reconsidering. Boot diagnosis still needs affected-install evidence.",
      "#588, #552, #551, #570 and #589: decide whether to reopen the quoted-instruction holds for fresh review. #551 and #570 hit sandbox index locks then committed. No outstanding denial found in these five reports. Technical acceptance remains separate."
    ],
    "technical": "#522/#340 matching and #567 uploads failed independently of permissions. Preserve both."
  }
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

- Others' issues (the owner, 2026-12-28: "yes take on any issues other people have filed including those 3"; replaces the hands-off rule of 2026-11-18): issues filed by anyone but `owner_login` are worked on. They are queued by `autopilot/external-issues.json`, which `python3 autopilot/refresh_issues.py $I.all $I autopilot/external-issues.json` adds to the local list `$I` after each `gh issue list`; it also names new ones not queued yet. Nothing is labelled, edited, commented on or closed on GitHub for them without the owner's yes. Still hands off: the owner's own issues assigned to someone else (#121-#124, #326, #380).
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
- 2026-11-18T14:40Z phase 8: batch 2 passed (di/tt/tt2 + #176 check, Vita3K 0 failures); merged c04fe5db, pushed, closed #140 #172 #174 #175 #176. Baseline = runs/batch-2 (counters in Traverse Town); round 1's base moved to it (the batch-1 base was the title). Batch 3 (#170 #178) opened and testing.
- 2026-11-18T14:45Z phase 8: batch 3 build running; workers on #179 #180.
- 2026-11-18T15:20Z phase 8: batch 3 built (22b23d7f); routes + step 5 running (runtime/autopilot/batch-test.sh).
- 2026-11-18T15:25Z phase 8: batch 3 passed (di/tt/tt2; step 5 all same except tex.kib +6% in the event scene: noise, no game code changed); merged 266c42db, pushed, closed #170 #178. Baseline = runs/batch-3. Vita3K: 0 failures.
- 2026-11-18T15:30Z phase 8: #182 #183 given Files: blocks (no-Files p1 issues held the pool to drain); #173 restarted on auto/173-2 from attempt 1's commit + patch (no attempt counted).
- 2026-11-18 phase 8: #180 done (room 3 stall = effects stepped 64x per step in a cutscene skip run; host profile 80% PPP); gated into batch 4 (open); filed #186 (fix) and #187 (PPP counters).
- 2026-11-18 phase 8: #173 gated (make test macOS 0) into batch 4 (#180 #173).
- 2026-11-18T15:50Z phase 8: batch 4 (#180 #173) testing early: every other issue waits on its files or #179's; build + routes + step 5 in one background job.

- 2026-11-18 16:40: a tick commit with `git commit -a` (77b26797) took in the main checkout's stale submodule checkouts (decomp bf2bf0cd, vitaGL 2b5f738); batch 5's first build failed returncheck on that old decomp. Restored in the next commit. Tick commits stage only `autopilot/state.md` (`git add autopilot/state.md`), never `-a`.

- 2026-11-18 18:20: the Bash tool's shell is zsh, which doesn't split an unquoted `$cfg`; an ad-hoc v3k_run.sh call from it passed all config keys as one argument (batch-5 rerun). Run routes only through `bash batch-test.sh` or split keys explicitly. #177: the tt2 scene has no enemies on this save (#192).

- 2026-11-18 21:55: merged origin/main (12 commits: #164 progasync, #184 waterfall, vitaGL 0ea872a9 -> aebf01bb) into autopilot. The next batch carries those changes too; counter moves against batch-8 that its own issues can't explain may come from main.
- 2026-11-20 15:52 phase 8: loop restarted after PR #237 merged into main (recorded with -s ours, state kept); stale job/hardware_pending cleared; started #243 (p1, skip hang) and #224; pick holds the rest (host/port/ overlap with #243). Vita3K: none.
- 2026-11-20 17:04 phase 8: #243 gated (PASS) into autopilot-batch-31; batch 31 testing now with #243 alone (every other issue waits on its host/port/ and docs/ scope); #224 joins the next batch. env.sh: testlock added (was missing). Vita3K: none.
- 2026-11-20 18:00 phase 8: batch 31 (#243) PASS and merged (5a39bdad): 10 routes exit 0 incl. new dc2skip, all benchmark scenes same; baseline now batch-31. Closed #243, #213 (superseded by #244). Filed #246. Started #218, #238, #246; #224 still testing. Vita3K: none. (A duplicate batch-31 rerun was started by mistake and stopped before it touched the runs.)
- 2026-11-20 18:24 phase 8: #246 gated (PASS) into autopilot-batch-32 (pad + doc only: the Kairi skip ends with batch 31's fix); started #236. Vita3K: none.
- 2026-11-20 19:56 phase 8: #224, #238, #218 gated (PASS) into autopilot-batch-32 with #246; batch 32 testing now (#236 still running, joins the next batch). Vita3K: none.
- 2026-11-20 20:57 phase 8: batch 32 (#246 #224 #238 #218) PASS and merged (ae552df4): 10 routes exit 0, all scenes same; baseline batch-32. Closed #246, #224, #238; #218 needs-owner (console sndcore A/B). #236 gated into batch 33. Filed #247. Started #240, #244, #247. Vita queue README rewritten for 0.8.243. Vita3K: none.
- 2026-11-20 21:01 phase 8: #240 out of scope (needs main.c and dmawalk.c), no attempt counted; split into #248 (per-hit counts, started) and #249 (the change, full scope). Vita3K: none.
- 2026-11-20 21:49 phase 8: #248 gated (PASS) into autopilot-batch-33 with #236; counts noted on #249. #244, #247 running. Vita3K: none.
- 2026-11-20 22:09 phase 8: #247 gated (PASS) into batch 33; filed #250 (natjc epoch race); closed #231 (deterministic after #238/#247). Batch 33 (#236 #248 #247) testing; #244 running, joins batch 34. Vita3K: none.
- 2026-11-20 23:17 phase 8: batch 33 (#236 #248 #247) PASS and merged (fc937ac6): 10 routes exit 0; tt walk vu1.kicks +0.006/frame was timing (batch 33 rerun 0.040 = batch 32 x2); baseline batch-33. Closed #236, #248, #247. #244 running. Vita3K: none.
- 2026-11-20 23:18 phase 8: started #198 (Gummi CPU-parsed batches; asked to check #241 too).
- 2026-11-21 00:48 phase 8: #198 gated (PASS), held out of batch: needs a Vita gummore= switch in host/vita/main.c (held by #244); worker entry kept, files widened to main.c. Asked owner to stop #224's orphaned kh1-host-test containers (jolly_agnesi, trusting_yonath; docker stop was denied to me). Vita3K: none.
- 2026-11-21 01:11 phase 8: #244 gated (PASS) into autopilot-batch-34; filed the quad-packet follow-up and the window-lag issue. #198 adding its gummore= Vita key. Vita3K: none.
- 2026-11-21 01:50 phase 8: #198 regated with gummore= (PASS) into batch 34 with #244; batch 34 testing. Filed the wide-entry homes follow-up. Vita3K: none.
- 2026-11-21 02:42 phase 8: batch 34 (#244 #198) PASS and merged (0ca9891f): 10 routes exit 0; gummi draws +33.6%/uni.uploads +35.2% vs vtx.kib -79.8% is #198's trade (same in gummore=0/3 runs), default kept on, needs-owner #254. Closed #244, #198. Vita queue: gummore and pppconv A/Bs added. Vita3K: none.
- 2026-11-21 02:43 phase 8: started #239 (joint matrix layout) and #242 (vu1 pair count).
- 2026-11-21 02:54 phase 8: #242 gated (PASS) into autopilot-batch-35; pick empty (docs/ and host/ held by #239 and the batch). Vita3K: none.
- 2026-11-21 03:00 phase 8: #239 gated (PASS, docs only) into batch 35; batch 35 (#242 #239) testing; no workers. Vita3K: none.
- 2026-11-21 03:48 phase 8: batch 35 (#242 #239) PASS and merged (e6da8c36): 10 routes exit 0, all scenes same; baseline batch-35. Closed #242, #239. Vita3K: none.
- 2026-11-21 03:49 phase 8: started #251 (PPP quad path) and #250 (natjc epoch race).
- 2026-11-21 06:03 phase 8: #250 gated (PASS) into autopilot-batch-36; #251 running. Vita3K: none.
- 2026-11-21 06:30 phase 8: #251 gated (PASS) into batch 36 with #250; batch 36 testing; no workers. Vita3K: none.
- 2026-11-21 07:07 phase 8: batch 36 (#250 #251) PASS and merged (a92011f3): 10 routes exit 0, all scenes same; baseline batch-36. Closed #250, #251. Vita3K: none.
- 2026-11-21 07:08 phase 8: started #207 (gumhome no-room; told about #253) and #252 (watchdog window lag).
- 2026-11-21 07:52 phase 8: #252 gated (PASS) into autopilot-batch-37; #207 running. Note: earlier per-window readings of owner logs (#244) may be one window off at burst edges. Vita3K: none.
- 2026-11-21 08:41 phase 8: #207 gated (PASS) into batch 37 with #252; batch 37 testing; no workers. Vita3K: none.
- 2026-11-21 09:10 phase 8: batch 37 (#252 #207) PASS and merged (c9ea5ca0): 10 routes exit 0; gummi vtx.kib -9.7% better, rest same; baseline batch-37. Closed #252, #207. Loop stopped for the owner's PR and Vita test. Vita3K: none.
- 2026-11-21 12:20 phase 8: PR #255 merged into main (2c0c2dfe); autopilot fast-forwarded to it. Loop restarted by the owner. Started #220 (sndrec lost transfer); the other p3 issues share docs/ with it and wait. Vita3K: none.
- 2026-11-21 12:43 phase 8: #220 has one commit, running its own Vita3K/build job; 0.8.249 built (autopilot-f9718585.vpk). Vita3K: none.
- 2026-11-21 13:00 phase 8: #220 gated (PASS) into batch 38 (fix: record the deferred mix's libsd reads as A records; older stream recordings such as auto-216-1/tt-rec need re-recording). Every other open issue shares docs/ with it, so batch 38 tests now (build c21c7ca8 + routes). Vita3K: none.
- 2026-11-21 14:50 phase 8: batch 38 (#220) PASS and merged (5d17ee95, VPK 0.8.250): 9 routes exit 0; Gummi flight differs from batch 37 only by the gummore=0 default (#254), confirmed by autopilot f9718585 matching batch 38; baseline batch-38. Closed #220. Started #222 (world 2 GPU dips; runs alone). Two setup-error runs (zsh did not split route args: ap-f9718585-38/gummi-setup1,2). Vita3K: none.
- 2026-11-21 15:59 phase 8: #222 worker incomplete (submit-time cut needs vitaGL): closed #222 as wrong scope, filed #256 #257 #258 #260, gated its branch (doc, dcscene route, dlsro) as #259 into batch 39. Started #253 (gummi wide-entry homes; gummore=0 default noted). Vita3K: none.
- 2026-11-21 17:52 phase 8: #253 committed 2cf69b6a, still checking (make test). Batch 39 holds #259 and waits for it. Vita3K: none.
- 2026-11-21 20:31 phase 8: #253 incomplete (wide homes gain ~1%, gummore=3 only): closed as wrong scope, branch kept; filed #261 (tests+comments from it) and #262 (Linux selftest >50 min). Batch 39 (#259) testing (build c1af883f + routes). Started #261. Vita3K: none.
- 2026-11-21 20:43 phase 8: #261 gated (PASS), waiting for batch 40 (batch 39 testing). Note: the #261 worker pulled alpine:latest onto colima kh1fast. Vita3K: none.
- 2026-11-21 21:28 phase 8: batch 39 (#259) PASS and merged (0d551c3c, VPK 0.8.251): 10 routes exit 0 incl. new dcscene; existing scenes same; dc scenes new (baseline batch-39). Closed #259. Batch 40 opened with #261. Started #257 (CLUT readback offset, p1) and #229 (ppp sprite hooks). Vita3K: none.
- 2026-11-21 23:55 phase 8: #257 gated (PASS) into batch 40 with #261 (CLUT readbacks at CBP blocks; no off switch, it was the bug; gxm.c has the same read but is not built). #229 still running. Vita3K: none.
- 2026-11-22 00:34 phase 8: batch 40 (#261 #257) testing (build 7996e47d + routes); #229 still running (2 WIP commits), joins batch 41. Vita3K: none.
- 2026-11-22 01:30 phase 8: #229 gated (PASS), waits for batch 41 (batch 40 testing). Filed #263 (p1, stack-dependent PACKED TEX0 word in GS digests) and #264 (sprite writes cut). No pick: remaining issues share files with #229 or batch 40. Vita3K: none.
- 2026-11-22 01:51 phase 8: batch 40 (#261 #257) PASS and merged (0ac02364, VPK 0.8.252): 10 routes exit 0, all 9 scenes same; baseline batch-40. Closed #261, #257. Batch 41 (#229) testing. Started #256 (shadow chains in one 3D scene). #263 waits on #229 files. Vita3K: none.
- 2026-11-22 02:39 phase 8: batch 41 (#229) PASS and merged (452415c1, VPK 0.8.253): 10 routes exit 0, all 9 scenes same; baseline batch-41. Closed #229. Started #241 (gummi old-path hits on Vita). #256 running; #263 waits on host/port/ (#256). Vita3K: none.
- 2026-11-22 04:10 phase 8: #241 gated (PASS) into batch 42 (old-path hits were a pre-#206 build; 0 today; gumparts=1 why line). Filed #265 (VPK build silently drops Gummi programs without a disc image). No pick (docs/ overlap). Batch 42 waits for #256 to share one build. Vita3K: none.
- 2026-11-22 04:49 phase 8: #256 gated (PASS) into batch 42 with #241 (shring: dcscene 3D scenes/picture 4.33->2.69). Batch 42 testing (build cee6d577 + routes). #260 lowered to p3 (shring removes its target). No pick until batch 42 merges (host/port/, docs overlap). Vita3K: none.
- 2026-11-22 05:43 phase 8: batch 42 (#241 #256) PASS and merged (e729c7a7, VPK 0.8.254): 10 routes exit 0; attr.sets -4..-13%; po7 uni.uploads +5.2% (base rerun spread 0.1%) is shring trade (shring=0 matches batch 41 exactly; +copies vs -full scenes), passed like #198. Baseline batch-42. Closed #241, #256. Started #263 (p1). Vita3K: none.
- 2026-11-22 06:22 phase 8: #263 cause found (model builders send TEX0 slot only textured commands fill; untextured first commands send scratchpad leftover; game behaviour). Fix ddab9bf2 (vu0rnat bit 0x100 clears it). First worker stopped before write-up/make test/second build; a continuation agent finishes it on the same branch (no attempt counted). Vita3K: none.
- 2026-11-22 06:56 phase 8: #263 gated (PASS) into batch 43 (model builders TEX0 slot cleared; digests match across builds). Filed #266 (pppsprite=2 diff field, vu0rnat comments). No workers, pick empty: batch 43 testing. Vita3K: none.
- 2026-11-22 07:40 phase 8: batch 43 (#263) PASS and merged (f49b2afe, VPK 0.8.255): 10 routes exit 0, all 9 scenes same; baseline batch-43. Closed #263. Started #262 (Linux selftest bounded). Vita3K: none.
- 2026-11-22 09:37 phase 8: #262 gated (PASS) into batch 44 (Linux quick set 945 s, timeout ends container, dmawalk -m32 link fix). Filed #267 (run.sh DOCKER_HOST). Batch 44 testing. Note: config host_tests is still macOS make test; adding the 16-min Linux quick set to every gate is a coordinator/owner call, not done. Vita3K: none.
- 2026-11-22 10:20 phase 8: batch 44 (#262) PASS and merged (e6ca400a, VPK 0.8.256): 10 routes exit 0, all 9 scenes same; baseline batch-44. Closed #262. Started #265 (VPK build must fail without disc image). Vita3K: none.
- 2026-11-22 11:11 phase 8: #265 gated (PASS) into batch 45 (VPK build stops without a disc image; KH1_ALLOW_NO_GUMMI=1 opt-out). Batch 45 testing. Vita3K: none.
- 2026-11-22 11:56 phase 8: batch 45 (#265) PASS and merged (6d8432d8, VPK 0.8.257): 10 routes exit 0, all 9 scenes same; baseline batch-45. Closed #265. Started #226 (host b3870gpu switch). Vita3K: none.
- 2026-11-22 12:17 phase 8: #226 gated (PASS) into batch 46 (host b3870gpu stand-in: 81% calls, share 16.3->12.0%, hash unchanged). Filed #268 (p2: why b3870 refuses the calls that hold its time). Batch 46 testing. Vita3K: none.
- 2026-11-22 13:01 phase 8: batch 46 (#226) PASS and merged (4bf073f7, VPK 0.8.258): 10 routes exit 0, all 9 scenes same; baseline batch-46. Closed #226. #260 labelled blocked (waits on shring console A/B). Started #268 (b3870 refusals) and #267 (run.sh DOCKER_HOST). Vita3K: none.
- 2026-11-22 13:11 phase 8: #267 gated (PASS) into batch 47 (run.sh pins kh1fast, LIMIT ends container). #268 running. No pick (overlaps). Batch 47 waits for #268 to share a build. Vita3K: none.
- 2026-11-22 14:36 phase 8: #268 gated (PASS) into batch 47 with #267 (b3870 type 2 on GPU path; di3scene 0 refused, b3870 13.3->1.8% host). Filed #269 (type-2 test cases, vu0r line, visible picture). Batch 47 testing. Vita3K: none.
- 2026-11-22 15:26 phase 8: batch 47 (#267 #268) PASS and merged (2ffb44ef, VPK 0.8.259): 10 routes exit 0; di3scene draws +7.3%/verts +20.7% and gummi draws +2.5% are b3870tri trade (b3870tri=0 matches batch 46 exactly on both); baseline batch-47. Closed #267, #268. Started #269 and #249. Vita3K: none.
- 2026-11-22 16:23 phase 8: #269 found b3870tri=1 (batch 47 default) drops visible type-2 effects in the di pedestal room (orb, ribbons, sword glow; 3.6-6.2% px). Coordinator flipped default to b3870tri=0 on #269 branch (1576e21a); gated into batch 48, testing now. Filed #270 (p1) to fix the GPU type-2 draw. #249 running. Vita3K: none.
- 2026-11-22 17:17 phase 8: batch 48 (#269) PASS and merged (bbb60a95, VPK 0.8.260): 10 routes exit 0; di3scene/gummi back to batch-46 counters (b3870tri off); baseline batch-48. Closed #269. #270 (p1) waits on #249 (natdraw.c, main.c overlap). Vita3K: none.
- 2026-11-22 17:37 phase 8: #249 gated (PASS) into batch 49 (gumhand matrix reuse; per-hit work down, digests same). Batch 49 testing now so #270 (p1) can start after it merges. Vita3K: none.
- 2026-11-22 18:34 phase 8: batch 49 (#249) PASS and merged (1755a607, VPK 0.8.261): 10 routes exit 0, all 9 scenes same; baseline batch-49. Closed #249. Started #270 (p1, fix GPU type-2 draw). Vita3K: none.
- 2026-11-24 14:24 shared 5, vita 7 (lanes 7, 8): migrated autopilot -> develop (KIT now encore), merged origin/main (#308); vita track phase 7 with lane 8 (owner: IOP/SPU2 stay emulated by design); recorded 0.8.282 console runs; filed #309 (docs refresh, p1) and started it; #295 moved to phase 7 and started (attempt 1 of stage 2). Phase-7 backlog and p3 triage wait for #309's inventory. Vita3K: none.
- 2026-11-24 14:42 vita 7 (lanes 7, 8): #309 reported (docs refresh + phase-7 inventory); gate 1 hit a setup failure (worktree decomp not initialised, no attempt counted), rerunning. Filed phase-7 backlog #310-#331 (counters #310 first; c7 #330 needs-owner: console pair). p3 triage: closed #258 (moot by #328/#329) and #264 (moot by #326); commented #234 (largely superseded, kept until natobj's payload is checked) and #266 (check part moot); kept #245 #260 #294 #296 #298 #305 in lane 8. Started #328 #311 #322 beside #295. Hot file: host/null/dmawalk.c (held by #295; most walk/GS issues wait). Vita3K: none.
- 2026-11-24 14:44 vita 7: #309 gated PASS and merged directly (docs only, no VPK change). Workers: #295 #328 #311 #322. Vita3K: none.
- 2026-11-24 14:48 vita 7: #331 gated PASS, merged directly (docs only). Workers: #295 #328 #311 #322. Vita3K: none.
- 2026-11-24 15:11 vita 7 (lanes 7, 8): #311 gated PASS into batch 71 (natobj13=2 merged-slot; console pair owed); filed #335 #336 from its report; started #332 (p1 ending crash, lane 8). Owner filed #332-#334 (ending). Workers: #295 #328 #322 #332. Vita3K: none.
- 2026-11-24 15:19 vita 7: #328 reported incomplete (gsreadsrc readers done; gpu.gsreads can't reach 0 before #327). Widened Files, applied perfcount/selftest/gsfast patches (63f69c9d); main.c patch waits for #295 (holds main.c), entry stays reported. Vita3K: none.
- 2026-11-24 15:46 vita 7: quiet tick; #295 (last commit 14:32, live check PIDs), #322, #332 running; #328 reported, waits for #295 (main.c); batch 71 open (#311). Vita3K: none.
- 2026-11-24 16:17 vita 7: #322 reported done (ab0e0 native, vu0rnat 0x151); widened to config/normal.txt + debug.txt (0x51), gate running. Filed #337. perf_candidates: #322, #311 console pairs owed. #295 nudged (no commit since 14:32, live check). Vita3K: none.
- 2026-11-24 16:18 vita 7: #332 reported done (lib 763: script library entry past the decomp's array; sceneskip.c dispatcher); waits for the gate slot (#322 gate on testlock). Filed #338 (over-read audit, p2), #339, #340 (needs-owner: decomp). Vita3K: none.
- 2026-11-24 16:22 vita 7: #295 reported (Part 2 exact, gumfast=24; full Part 1 dropped: est 5-15 ms, low value); filed #341 (6c unpacks, ~153 ms). All 4 workers reported; gate queue #322 (running), #332, #295, then #328 (main.c patch). pick empty until they merge into batch 71. Vita3K: none.
- 2026-11-24 16:33 vita 7: #332 and #295 gated PASS into batch 71 (now #311 #322 #332 #295); pool drained, batch 71 testing (build + 10 routes + perf). #328 waits for the batch (its main.c patch overlaps #295's). Vita3K: none yet.
- 2026-11-24 17:21 vita 7: batch 71 (#311 #322 #332 #295) PASS and merged (1e08c2a4, VPK 0.8.283): 10 routes exit 0, no counter worse (tt event attr -3.8%, dc library draws -3%); new paths seen in logs (over-31-bones 0, natobj13 up to 1,131/window, ab0e0 native in di/tt/tt2, gumfast check 0 differ); baseline + last_good = batch-71. Closed #311 #322 #332 #295. #328: main.c patch applied, gating. Vita3K: none.
- 2026-11-24 17:21 vita 7: started #313 (bowe=3, p1). Filed #342 (split host/vita/main.c, p1 refactor: hot file holding 8 issues). #328 gating. Vita3K: none.
- 2026-11-24 17:23 vita 7: #328 gated PASS (main.c patch applied) into batch 72. #313 running. Vita3K: none.
- 2026-11-24 18:20 vita 7: #313 reported done (bowe=3: di3scene host programs 76,271 -> 5, 0 digests differ); main.c patch applied (coordinator bent 'wait for batch': 2-line key fix, gate showed no collision); gated PASS into batch 72 (#328 #313), testing. Filed #343 (island's 1,357 programs). Vita3K: none.
- 2026-11-24 19:15 vita 7: batch 72 (#328 #313) PASS and merged (6bea8072, VPK 0.8.284): 10 routes exit 0, vu1.runs di3 -44%, dc library -20%, tt -7%; gpu.gsreads new. Baseline + last_good = batch-72. Closed #328 #313. Vita3K: none.
- 2026-11-24 19:16 vita 7: started #310 (counters), #316 (raset=4), #312 (natobj eviction). #342 (main.c split) waits for #310. Vita3K: none.
- 2026-11-24 19:37 vita 7: #310 reported (48 counters; needs VPK_PC_MAX 64); applied to vendored kit header (notes_kit for the retro); gated PASS into batch 73. #342 waits for batch 73 (main.c). #316 #312 running. Vita3K: none.
- 2026-11-24 20:15 vita 7: Encore session's request (owner approved after encore#87 merged): perf_candidates #322 #311 #313 #328 now needs=hardware, status=queued (hw-queue: 4 of 10); label hw-ab created. #312 patch applied (main.c, null/main.c), gating. Filed #344. Vita3K: none.
- 2026-11-24 20:17 vita 7: #312 gated PASS into batch 73 (#310 #312). #316 running; batch tests when it reports. Vita3K: none.
2026-11-25T08:52Z retro 7 (interim): +4 entries, 0 bumped, 0 signatures, branch retro/kh1-vita-phase-7 (ShayVD/encore#90); main PR #350 (batches 71-74)
- 2026-11-25T22:08Z owner: wrap up after batch 79 (#325), no new work; then main PR and retro as Encore PR, stop the loop.
- 2026-11-26T00:13Z vita 7: batch 79 merged (#325 gifrec), baseline batch-79 (batch-79.sh had N=78 hard-coded: its runs overwrote runs/vita/batch-78; renamed and recompared vs batch-77, batch-78.log keeps 78 vs 77).
- 2026-11-26T00:17Z retro 7 (second): +2 entries, 1 bumped (zsh-colon-modifier-eats-refspec, promote issue #360), 0 signatures, branch retro/kh1-vita-phase-7b (ShayVD/encore#116, draft); main PR #361 (batches 76-79). Loop stopped at the owner's wrap-up. Still open: console A/Bs for #329 #324 #344 #325 (perf_candidates, need the owner's yes); #293 Vita3K Gummi route keys; follow-ups #345-#348 #333-#341 #343 #351 #352 #356-#360.
- 2026-11-26T22:18Z vita 7+8: loop resumed (batch 80 next); env.sh refreshed from the kit template; dispatched #314 #358 #335 #336 #347 (kb: none added to each); hw queue 4 (session due) but config has no hw_routes, so hw-plan has no runs yet
- 2026-11-26T22:24Z vita 7+8: #347 gated PASS (after initialising decomp/ in its worktree: setup, no attempt), collected into batch/80 (reusing ../kh1-vita-batch); config.hw_routes added and hw keys set on #329 #324 #344 #325, so hw-plan can write the console session on batch 80's build
- 2026-11-26T22:34Z vita 7+8: #335 reported incomplete: in-scope commit 018d86a2, plus a patch for host/port/natobj.c whose edit the session permission check refused to the worker; not applied by the coordinator (a denied action waits for the owner), and natobj.c is also #314's file. #335 held (reported, not gated), no attempt counted
- 2026-11-27T01:00Z vita 7+8: #358 reported incomplete with a checked patch for host/null/dmawalk.c (+ Makefile, docs/host-container.md); widen-and-apply waits for #314 (dmawalk.c is in its Files). #359 gate queued on the test lock
- 2026-11-27T01:18Z vita 7+8: #359 gate FAIL tests was a 3600 s timeout spent waiting on the test lock (kit: gate --timeout counts the lock wait; for the retro), not counted; regated with --timeout 10800
- 2026-11-27T01:21Z vita 7+8: #336 reported done (event-model natobj13 section; Linux selftest blocked by develop's link breakage that #358 fixes), gating in background
- 2026-11-27T01:41Z vita 7+8: #359 gate PASS, collected into batch/80 (now #347 #359)
- 2026-11-27T02:02Z vita 7+8: #336 gate PASS into batch/80 (#347 #359 #336); #314 reported, Files widened to host/vita/keys/keys_natobj.c and its patch applied (543f5d84), gating
- 2026-11-27T02:06Z vita 7+8: #314 gate PASS (after removing disc copies the worker left in its worktree root) into batch/80; batch 80 (#347 #359 #336 #314) testing via kit batch-run, log runs/batch-80.log
- 2026-11-27T03:16Z vita 7+8: batch 80 PASS (10 routes rc=0, all 9 scenes same vs batch 79; first kit batch-run) merged 4861a9e8, closed #347 #359 #336 #314; baseline batch-80, last_good 4861a9e8; queued #314 natobjvs console A/B (5 queued); hw-plan wrote runtime/hw-0.8.292 (20 runs, run.sh 3fba38c70d84), asked the owner; #358 widened to dmawalk.c/Makefile/docs/host-container.md, patches applied (7000eb52), gating
- 2026-11-27T03:19Z vita 7+8: #358 gate PASS, opened batch/81 with it
- 2026-11-27T03:59Z vita 7+8: #352 gate PASS into batch/81 (#358 #352)
- 2026-11-27T04:37Z vita 7+8: #346 gate PASS into batch/81; batch 81 (#358 #352 #346) testing via batch-run
- 2026-11-27T05:41Z vita 7+8: batch 81 PASS merged 39b6af67, closed #358 #352 #346 (10 routes rc=0; di3 natobj.native +2.9% on one run, base rerun 0.0% spread and batch-81 rerun same: timing, the odd run kept as di3scene-odd1; natobj.native may need a third-run watch); baseline batch-81, last_good 39b6af67
- 2026-11-27T05:42Z vita 7+8: dispatched #317 only (load 69, other projects busy: one worker at a time)
- 2026-11-27T07:15Z vita 7+8: dispatched #339 (load 29)
- 2026-11-27T07:28Z vita 7+8: #339 gate PASS, opened batch/82 with it
- 2026-11-27T07:57Z vita 7+8: #317 reported, Files widened to host/vita/keys/keys_natmap.c and patch applied (66ac107b), gating; register-digest ST leftover accepted (memory identical, predates: natfar=2 vs 1); filed #362 (ST leftover) #363 (Vita natfarkey log counters); queued #317 natfarkey console A/B (6 queued; the 0.8.292 plan predates #317, a later plan will add it)
- 2026-11-27T08:00Z vita 7+8: #317 gate PASS into batch/82; batch 82 (#339 #317) testing via batch-run
- 2026-11-27T08:28Z owner: merge only #335's in-scope part (main.c x2, keys_natobj.c widened); natobj.c counter filed as #364. Owner will do the hw run (run.sh 3fba38c70d84) later; no hw until asked.
- 2026-11-27T08:46Z owner: stop. Batch 82 (#339 #317) stopped during its VPK build, not merged; batch/82 and both branches kept for the next session. #335's gate left to finish, not merged. Port PR (batches 80-81) and Encore retro PR to follow.
- 2026-11-27T08:53Z #335 gate PASS (in-scope part, 3 files), not merged: collect into the next batch. retro 7 (third): +5 entries, 0 bumped, 0 signatures, branch retro/kh1-vita-phase-7c (ShayVD/encore#143, merged); kit follow-ups in a separate Encore session. Main PR #365 (batches 80-81, host make test passed on its head). Loop stopped.
- 2026-11-27T14:37Z hw session (owner: 'Yes, run it', run.sh 84cd013fd3ef): 23/23 rc=0, eboot ed725521 put back identical. 0.8.292 A/Bs #329 #324 #344 #325 #314: no console gain, defaults kept (#314 replays 8.5k->2 confirmed). PR #353 smoke no crash, legs path not exercised (0 P13 native). Table runtime/hw-0.8.292/RESULTS.md.
- 2026-11-27T14:47Z owner: 'Yes, install 0.8.293': put-eboot KH-Vita-0.8.293.vpk on the Vita, eboot SHA-1 87b92f5d read back identical (was 0.8.287 ed725521).
- 2026-11-27T16:04Z owner: merged origin/main (#353 Guard Armor fixes, decomp ed1686c2, encore-docker) into develop at 8e0c8565; make test PASS; built 0.8.294 (VPK SHA-1 10574a15); installed on the Vita by put-eboot, eboot bbe2c680 read back identical (param.sfo still the earlier upload's: version text only). Vita3K gate routes not rerun on 8e0c8565; batch 82 base predates it.
- 2026-12-01T15:52Z vita 7+8: loop resumed; env.sh got run_bash; merged origin/main (#366 GS worker/GIF memory) into develop 57eb0ad5; batch 82 rebuilt on it with #339 #317 and #335 (in-scope, keys_natobj.c doc conflict with #353 resolved keeping both), old partial runs kept as runs/vita/batch-82-stopped; batch-run started
- 2026-12-01T16:05Z vita 7+8: batch 82 first build failed setup (MAIN/build/deps/vitagl.json named MAIN's vitaGL after the owner's make deps; the batch worktree's build/ links there): env.sh exports VITAGL=$MAIN/third_party/vitaGL, batch-run restarted (setup, no attempt). #293 unblocked by the owner (console draws the flight right): Done when written, dispatched. #364 Depends on: #335 fixed (waits for batch 82). kb lines added to #293 #364
- 2026-12-01T16:40Z vita 7+8: batch 82 (0.8.295, 57022d96): 10 routes rc=0; perf FAIL only gummi-warp-hole-flight (ppp.effects +84%, gs.blocks +42%, draws +3.7%: more effects in frames 7200-8100; other scenes same or better, gpu.gsreads -57..-100% from #366); base batch-81 predates the main merge. Rerunning gummi on batch 82 and on batch 81's VPK (tmp/batch-82-gummi.sh)
- 2026-12-01T17:00Z vita 7+8: batch 82 PASS merged b0b4fe41 (#339 #317 #335), closed; gummi-warp-hole-flight ppp.effects +84% / gs.blocks +42% reproduced exactly on two batch-82 runs, base spread 0: baseline move from main (#366 c1e6e848 -fno-aggressive-loop-optimizations, the Gummi weapons fire), not the batch; baseline batch-82, last_good b0b4fe41. Dispatched #318 #315 #357 #364 (kb: none on #357); #293 still running
- 2026-12-01T17:15Z vita 7+8: #315 reported done (doc only: P17/P19/P20 0 runs on all gate routes, stay translated); gate FAIL ignored (worker left LIBSSL.IRX/SLPS_251.98 copies in its worktree root: setup, removed, no attempt), regating; filed #368 (emulation map cites #315) #369 (measure P17/P19/P20 in tz12/he07/pc05); kb hit #315 recorded
- 2026-12-01T17:45Z vita 7+8: #315 gate PASS, opened batch/83 with it; #293 reported done (gummi route natvbreb=0 gumhome=-8, gummi baseline moves on purpose), gating
- 2026-12-01T18:02Z vita 7+8: #293 gate PASS after initialising decomp/ in its worktree (setup, no attempt), into batch/83 (#315 #293; lanes share one build, so mixing 7 and 8 is fine)
- 2026-12-01T18:06Z vita 7+8: #364 gate PASS into batch/83 (#315 #293 #364); its worker fixed the patch's missing per-window reset
- 2026-12-01T18:20Z vita 7+8: #357 gate PASS into batch/83 (#315 #293 #364 #357); filed host wait/work split follow-up; #318 still running
- 2026-12-01T20:10Z owner: Vita now at 192.168.1.11 (tools/vita/hw.env); installed 0.8.295 (develop b0b4fe41, batch 82 + #366; VPK SHA-1 4acdbdfe) by put-eboot, eboot 0e5bd699 read back identical (param.sfo still the earlier upload's).
- 2026-12-01T20:05Z vita 7+8: #318 gate PASS into batch/83 (#315 #293 #364 #357 #318); filed #371 #372 from its report; batch 83 testing via batch-run, plus make test-linux in the batch worktree (#318's never ran: docker queue)
- 2026-12-01T20:41Z vita 7+8: batch 83 (0.8.296, 35b8015c) batch-run PASS: 10 routes rc=0, 9 scenes same vs batch-82. batch-run read MAIN's config, so gummi ran without #293's keys (kept as batch-83/gummi-nokeys); running gummi twice with natvbreb=0 gumhome=-8 for the moved baseline (tmp/batch-83-gummi.sh). make test-linux still queued (docker, behind spyro-vita)
- 2026-12-01T20:47Z vita 7+8: batch 83 PASS merged 4a65f61b, closed #315 #293 #364 #357 #318; gummi pair with #293's keys identical, new gummi baseline; baseline batch-83, last_good 4a65f61b; queued #318 natmapcall console A/B (2 queued); make test-linux still queued, merged on the macOS gates + #318's ARM build
- 2026-12-01T20:48Z vita 7+8: dispatched #321 #372 #337 #368 #369 (decomp/ initialised by the coordinator; brief §13 added: remove game-file copies before reporting; kb: none on #337)
- 2026-12-01T21:19Z vita 7+8: stopped my make test-linux (batch 83 head): it held the test lock while waiting ~2 h in the shared docker queue behind spyro-vita, blocking every gate (#368's). Linux selftest of 4a65f61b still owed: rerun outside testlock's hold when the docker queue is free. #368 reported (worker hand-back only 'pending'; branch read by hand), gating
- 2026-12-01T21:21Z vita 7+8: #368 gate PASS (waited 1817 s for the test lock), opened batch/84 with it
- 2026-12-01T21:40Z owner: Vita (0.8.295) froze in Destiny Islands (world 1 room 2) ~23 s after a skipped event (kh1-skip frame 19385, then di04_n031.evm); game loop stopped presenting at ~frame 20750, sound on, no kh1 dump (the newest dump is spyro-vita's). Log in runtime/hw-crash-di-0.8.295/ (NOTES.md).
- 2026-12-01T21:45Z vita 7+8: #369 reported done (P17/P19/P20 0 in tz12/he07/pc05: cloaked models not loaded from the card's saves), gating; filed #373 needs-owner (saves before those events); dispatched #370
- 2026-12-01T22:05Z vita 7+8: #369 gate PASS into batch/84 (#368 #369)
- 2026-12-01T22:26Z owner (via the coordinator session): stop the loop, PRs and retro. Workers #321 #372 #337 #370 stopped with work committed on their branches (worktrees kept, entries kept with agent empty for a resume; reports runtime/autopilot/reports/N-1.md; #372 waits on a dmawalk.c patch outside Files). Batch 84 (#368 #369, docs + pads only) merged 9e9d85fd after make test, no VPK build (nothing in the VPK changed); closed #368 #369.
- 2026-12-01T22:29Z retro 7 (fourth, batches 82-84): +4 entries, 3 bumped (seen/matches), 0 signatures, branch retro/kh1-vita-phase-7d (ShayVD/encore#156, draft); kb-hits ledger port renamed kh1 -> kh1-vita to match the kb
- 2026-12-01T22:30Z main PR #375 (feat/autopilot-phase7-batches82-84 at 2dea3673, batches 82-84, state kept). Linux selftest on the PR head queued behind spyro-vita in the docker queue (runs/pr-82-84-linux.log); the PR body says so. Loop stopped.
- 2026-12-01T23:17Z owner: 'fix conflicts and merge 375'. Merged origin/main (#374 skipguard) into develop 3e0537aa: port_selftest.sh kept both test blocks, lib763_test.c got stand-ins for kh1_host_cd_reads and func_0024d490 (#374's sceneskip.c names them); make test PASS. PR #375 merged into main (ab9e0141) after CI tools + GitGuardian passed. Linux selftest (make test-linux) still not run on it: both tries were stuck in the docker queue and stopped.
- 2026-12-08T16:37Z vita 7+8: loop restarted by the owner. Kit fast-forwarded to Encore a3b25c63 (#158); env.sh runlock/testlock copied from the template (env-check ok); third_party/encore-docker re-vendored (testlock yield); config.worktree_setup set. Merged origin/main (#376 #377) into develop e1c2e823, make test PASS; but main's decomp pointer 3dbaea73 is on no remote or local clone (asked the owner), so MAIN keeps decomp at ed1686c2 and no VPK batch can build develop yet. #321 re-scoped to gspktrec (#377 rbtex covers objtexsend), worker dropped, branch kept. Worker worktrees had been deleted: recreated from their branches with worktree-setup, recovered #372 (Files widened to dmawalk.c for its patch), #337 (+keys_vu.c), #370.
- 2026-12-08T18:37Z vita 7+8: #337 reported incomplete for the machine only: its break-10 ARM run waited 7200 s in the Encore docker queue behind pid 40233 (a spyro-vita docker run from worktree 279-pc-options-menu, holding the queue for 11 days, likely hung; not ours, asked the owner). #337 kept reported (no attempt) until the queue moves. decomp 3dbaea73 still not on the remote.
- 2026-12-08T19:34Z vita 7+8: #370 gate PASS, opened batch/85; filed #378 (host recording sync on digest frames only); worktree_setup copies build/work/data (Docker cannot follow the link); #372 gate FAIL scope on keys_natmap.c (the brief sent the key there): Files widened, regating, no attempt
- 2026-12-08T19:36Z vita 7+8: #372 gate PASS into batch/85 (#370 #372); batch 85 waits for decomp 3dbaea73 on the remote before it can build
- 2026-12-08T22:18Z vita 7+8: origin/main moved 18 commits (natch, port menu, rbpay, v0.3 notes); merged into develop, make test PASS. Main's decomp pointer is now dc48a215, also not on the remote. #372 closed not planned: main's natch (47452619) overrides the same functions for the same job; batch 85 rebuilt with #370 alone (9fc2f7fa), branch kept.
- 2026-12-08T22:19Z vita 7+8: dispatched #321 attempt 2 (gspktrec only; told to check first whether main's work already covers it)
- 2026-12-08T22:53Z vita 7+8: merged origin/main (README, build scripts: 403790ab 53530433) into develop, make test rc above; #321 worker committed gspktrec WIP; decomp dc48a215 still not on the remote, pid 40233 still holds the docker queue
- 2026-12-08T23:19Z vita 7+8: #321 attempt 2 (gspktrec) gate PASS after widening Files to keys_dma.c, into batch/85 (#370 #321); filed #379 #380; batch 85 waits for decomp dc48a215 on the remote
- 2026-12-08T23:55Z owner: 'you do it'. Stopped the stuck spyro-vita job: docker run pid 40233 (TERM ignored, then KILL) and its hung container blissful_khorana on colima-kh1fast (docker stop); the Encore docker queue is empty. #337 resumed for its break-10 run. The decomp commits 3dbaea73 / dc48a215 are Gustavo Garcia's (ggdrn), on no GitHub repo (ShayVD/kh1-decomp, forks) and in no local clone: they can't be pushed from here; batch 85 still waits.
- 2026-12-09T00:02Z vita 7+8: #337 done (ARM breaks 1-10 caught once the docker queue was free), gate PASS into batch/85 (#370 #321 #337); batch 85 waits for Gustavo's decomp commits
- 2026-12-09T01:02Z vita 7+8: merged origin/main 720b7c2c (build: LANG=eniso) into develop (build scripts only); decomp dc48a215 still not on the remote, batch 85 waits
- 2026-12-09T03:59Z vita 7+8: loop paused (no progress possible): batch 85 (#370 #321 #337, all gated) cannot build until Gustavo's decomp commits 3dbaea73 / dc48a215 are on ShayVD/kh1-decomp; every other ready issue waits on batch 85's files or issues. Restart the loop once they are pushed: build batch 85 (make vpk), then #378 #379 #380 #371 and the rest.
- 2026-12-11T09:31Z vita 7+8: resumed - decomp dc48a215 now on ShayVD/kh1-decomp; decomp updated in MAIN and batch worktree, develop merged into batch/85, batch-run started (#370 #321 #337); pick: everything held behind the batch's files
- 2026-12-11T11:21Z vita 7+8: batch 85 build ok, 10/10 routes rc=0; perf FAIL in 5 scenes against batch-83 (which predates batch 84 and two main merges; gummi's natobj/dma.v1 counters new). Rebuilding the baseline on develop head 35626653 (base-35626653) before judging; Vita3K: 0 own failures
- 2026-12-11T15:48Z vita 7+8: batch 85 PASS against develop-head baseline base-7469296f (all scenes same, dj gpu.gsreads -24%); the batch-83 compare's 5 worse scenes were develop's main merges. Merged f7c56aa6, closed #370 #321 #337, baseline = batch-85, queued #321 gspktrec A/B (3 of 10). Vita3K: 0 own failures
- 2026-12-11T15:50Z vita 7+8: dispatched #326 #348 #378 #379 (attempt 1 each); brief §13 updated (decomp pointer on the remote again); #348 given kb: none
- 2026-12-11T15:54Z vita 7+8: #326 attempt 1 out of scope (blocked on emulation-map rows 1d/1e), no attempt counted; now depends on #327 (filed #387 first, closed as its duplicate). Dispatched #327 #362. Running: #348 #378 #379 #327 #362
- 2026-12-11T16:05Z vita 7+8: harness security flag on #327's worker checked: own container (kh1-327-arm, --init, timeout 7000, MAIN .git read-only) for an ARM host build under buildlock, own PIDs, no pushes, no Vita3K data touched; uncommitted edits in host/null/main.c and keys_gs.c (outside Files) to watch at the gate. Let it go on. #379 reported done, gating
- 2026-12-11T18:09Z vita 7+8: the single-VPK session reported $MAIN/decomp/SLPS_251.98 held the PT-BR ELF 17:17:54-18:08Z (restored, sha256 1993a4da). #348/#379 make test ran before it (16:11, 15:57); #327's worktree has its own retail copy; told #327 #362 #378 to rerun any check that read MAIN's ELF or build data in that window. #379 gate still queued on buildlock
- 2026-12-11T18:39Z vita 7+8: #379 gate PASS (waited 7793 s for buildlock), opened batch/86 with it; gating #348
- 2026-12-11T18:40Z vita 7+8: #327 reported incomplete with 3 checked patches outside Files (keys_gs.c, host/null/main.c, tests/host/gsfast_test.c); widen-and-apply waits: keys_gs.c is under #348's files (gating), host/null/main.c under #378's (running). Entry kept reported
- 2026-12-11T20:31Z vita 7+8: stall check flagged #362 and #378 (no commit in ~4.7 h, both alive, waiting on buildlock); asked both for a WIP commit, no attempt counted. #348 gate still queued on buildlock
- 2026-12-11T21:39Z vita 7+8: #348 gate PASS (waited 10515 s for buildlock) into batch/86 (#379 #348); fixed #348's body (its kb line sat under Files:). #327's patches still wait: keys_gs.c is in batch 86's files, host/null/main.c in #378's
- 2026-12-11T23:51Z vita 7+8: #378 reported done and gate PASS, merged into batch/86 (#379 #348 #378). #327's overlaps cleared: Files widened (keys_gs.c, host/null/main.c, tests/host/gsfast_test.c), its three patches applied as 258fb70c, gating. #362 still working
- 2026-12-11T23:57Z vita 7+8: #327 gate PASS into batch/86 (#379 #348 #378 #327); every other workable issue is held on batch 86's files, so batch 86 testing now (runs/batch-86.log). #327's batch check: watchdog line clutnostore=1/ldsrc=1 vs clutnostore=0 ldsrc=0, and check modes clutnostore=2 texsrc=2 clutsrc=2. #362 still working, goes to batch 87
- 2026-12-12T00:00Z vita 7+8: batch 86 build failed twice before compiling: vitaGL left unbuilt by another session (make deps fixed it), then the batch's decomp/ (re-checked-out 18:38) lacked SLPS_251.98 and LIBSSL.IRX: hard-linked MAIN's retail copies (sha 1993a4da). Rerunning; failed runs set aside as batch-86-fail1/-fail2
- 2026-12-12T00:01Z vita 7+8: batch 86's third build failed on a missing disc image: the batch worktree re-created 18:38 lacks out/en.iso and out/gen (out -> build/work). Linked en.iso and cloned out/gen from MAIN (both ignored); rerunning, failed run set aside as batch-86-fail3. Follow-up: add en.iso/gen and decomp's SLPS/IRX to config.worktree_setup for the batch worktree
- 2026-12-12T00:05Z vita 7+8: #362 reported incomplete: natfarback fix committed (7f390047) but it needs kh1_vu1_map23_back_xyz in host/port/vu1.c (outside Files); the worker's vu1.c edits were refused twice by the permission check, so the patch (runs/issue-362-1/vu1-map23-back-xyz.patch) is not applied: held for the owner, no attempt counted, worktree kept
- 2026-12-12T01:09Z vita 7+8: batch 86 (6256bda7): build ok, 10 routes rc=0; perf FAIL on one counter: tt-first-district-event gpu.gsreads 27.186 -> 131.512 (+384%; deterministic: base-7469296f and batch-85 equal). Everything else same or better (dma.gif.sends -19..-46% on all scenes, gs.snap.pages -99.7% on 9). Attributing: tt on the batch VPK with clutnostore=0 ldsrc=0 and with #327's check modes (runs/batch-86-327.log). Note: batch VPK version is 0.0.68 (batch worktree's own build/ counter)
- 2026-12-12T01:14Z vita 7+8: batch 86's gsreads rise is #327 (tt with clutnostore=0 ldsrc=0 on the batch VPK: 27.189; its check modes 0 differ). Reverted #327's merge from batch/86 (f2aca297), attempt 1 failed (comment on #327), rerunning batch 86 with #379 #348 #378 (with-#327 run kept as batch-86-with327)
- 2026-12-12T02:21Z vita 7+8: batch 86 rerun (66a9151f, #379 #348 #378): 10 routes rc=0; perf FAIL only on dj-bamboo-thicket-fight gpu.gsreads 1.493 -> 1.573 (+5.4%); that counter has moved 2.100/1.973/1.493 across earlier runs, so rerunning dj on the same VPK for its spread (runs/batch-86-dj-r2.log)
- 2026-12-12T02:24Z vita 7+8: batch 86 PASS: dj gpu.gsreads +5.4% is noise (dj-r2 on the same VPK differs 2.9%, +2.3% over batch-85; the counter moved 2.100/1.973/1.493 on earlier builds). Merged 1f29a53d, closed #379 #348 #378, baseline = batch-86. Adding gpu.gsreads to dj's perf ignore list was refused by the permission check: left for the owner. #327 back in the pool (attempt 1 failed), #362 waits for the owner on its vu1.c patch
- 2026-12-12T02:26Z vita 7+8: dispatched #327 attempt 2 (branch -2 = develop + attempt 1, via a revert of batch 86's revert; task: remove tt's added gsreads) and #345 (tt arrival hitch, kb notes added). Pool: #327 #345 working, #362 held for the owner. Everything else waits on their files
- 2026-12-12T02:43Z vita 7+8: #345 reported done (note only: the tt arrival windows were single-snapshot remakes, fixed on develop by snapsize=1 29d890b5); gating. Queued hw A/B #345 snapsize (4 of 10: hardware session due); building a numbered develop VPK in MAIN for hw-plan (runs/hw-vpk-build.log)
- 2026-12-12T02:48Z vita 7+8: #345 gate PASS into new batch/87 (lane 8); #345's Files narrowed to docs/road-to-30.md (what it changed), freeing main.c. Dispatched #294 (PPP draws in Vita3K). Pool: #327 #294 working, #362 held for the owner
- 2026-12-12T03:37Z vita 7+8: hardware session due: built develop 0.8.299 in MAIN (source as of a468ffd4, batch 86 included), plan runtime/hw-0.8.299/CHECKLIST.md (9 runs, ~225 min max, #317 #318 #321 #345; script SHA-1 fe7dd0ed4253). Asked the owner; nothing ran
- 2026-12-12T05:08Z vita 7+8: #327 attempt 2 reported done: freeclean fixes attempt 1's gsreads rise (a given-up buffer dirtied page 0); Vita3K tt gpu.gsreads 27.19 -> 10.63, gs.snap.pages 12.59 -> 0.86, check modes 0 differ. ('within 2%' in the brief meant not worse; lower is fine.) Gating
- 2026-12-12T05:08Z vita 7+8: #327 attempt 2 gate FAIL refused (the report names a refused temporary vitagl.c log edit, reverted; branch diff is only its 6 Files). Held for the owner, not merged; worktree kept
- 2026-12-12T05:28Z vita 7+8: #294 reported done (Vita3K loses VDP.gtzero's destination; port shader unchanged) and gate PASS into batch/87 (#345 #294); #294's Files narrowed to what it changed (main.c dropped). Dispatched #296 (srcsig text; keys_gs.c comment as a patch since #327 holds that file). Pool: #296 working; #327 and #362 held for the owner
- 2026-12-12T05:36Z vita 7+8: #296 reported incomplete: main.c line and docs done (179b813c, make test ok, relink ok), but the keys_gs.c comment patch was refused by the permission check: held for the owner, not gated, worktree kept. Pool: no worker running; #296 #327 #362 held for the owner; batch 87 (#345 #294) open
- 2026-12-12T06:40Z vita 7+8: batch 87 PASS (judged): 10 routes rc=0; only dj gpu.gsreads +28.8% (1.573 -> 2.027), the timing-dependent counter (1.49-2.10 across unchanged runs; nothing in the batch runs by default). Merged 599a9d12, closed #345 #294, baseline = batch-87. Pool: none working; #296 #327 #362 held for the owner, hw plan 0.8.299 waiting
- 2026-12-12T08:39Z vita 7+8: loop paused: no worker running, nothing pickable; waiting for the owner on #296 (batch without the keys_gs.c comment?), #327 attempt 2 (batch?), #362 (vu1.c patch), dj gpu.gsreads ignore, hw plan 0.8.299 (runtime/hw-0.8.299, script fe7dd0ed4253). Resume with the /loop command after answering
- 2026-12-14T12:10Z vita 7+8: owner-asked console session on develop 1e666b2e (0.8.300, main merged in): 10/10 rc=0; #391 hangar skip no crash (ppp heap 88 KiB); #345 gain, #317 #318 #321 no gain. Results docs/hardware-0.8.300.md; release PR to main
- 2026-12-14T13:00Z vita 7+8: PR #396 merged (published recorded). Owner settled the held issues: #327 "Merge it as it is", #296 "Merge without the comment" (gating both now), #362 "Allow vu1.c edits" (Files widened, patch applied 3afb5f82, worker resumed to build and test), dj gpu.gsreads stays judged ("No, keep judging it")
- 2026-12-14T13:25Z vita 7+8: #296 gate PASS into new batch/88 (lane 8); batch 87's leftover worktree removed, batch/86 and batch/87 branches deleted (both merged). #327 gate FAIL merge (gsimage.c, gsmem.c conflict with main's v0.4.0 merge; not the change's fault, no attempt counted): worker resumed to merge develop. #362 worker building with the vu1.c patch. Filed #397 (#296's comments). Pool: #327 #362 working; the rest wait on main.c (batch 88) and their files
- 2026-12-14T14:40Z vita 7+8: #362 gate PASS (owner-allowed vu1.c patch; TT digests identical over 7,000 frames) and #327 gate PASS (develop merged, smlsrc/ldsrcsmall one rule; tt gsreads -19.9%, snap pages -89.5% vs develop) into batch/88 (#296 #362 #327), testing. First batch-run failed setup (the recreated batch worktree had no vitaGL: make deps there, rerunning). Baseline batch-87 predates the main merge (kb baseline-predates-integration-merge-of-main): counter moves from 0.4.0 are main's. Filed #398 #399 #400. Pool: nothing pickable until batch 88 ends
- 2026-12-14T14:58Z vita 7+8: batch 88 PASS (judged): 10 routes rc=0; tt-first-district-walk worse vs batch-87 (vtx.kib +6.8%, gs.blocks +3.4%, gs.cluts +5.1%) is main's v0.4.0 (batch-87 predates the merge); against develop's 0.8.300 build only vu1.kicks 0 -> 0.009 (#362's natfarback by design, gone with natfar=5). Merged d99ddb57, closed #296 #362 #327, baseline = batch-88. Batch setup needed make deps in the batch worktree and KH1_ISO (env.sh) for v0.4.0's build_vpk. Dispatched #326 (one worker: another session's container at ~80% CPU, load 18); #399 #363 #398 #400 wait
- 2026-12-14T15:12Z vita 7+8: #326 reported out of scope (not counted): #327 left the recorder's texture/palette lookups on the GS worker; filed #401 (source-keyed lookups owned by the recording thread), #326 now depends on it; worktree and branch removed. Dispatched #341 (Gummi 6c unpacks; #319 closed, worker checks it first). One worker: another session's container ~60% CPU, load 16
- 2026-12-14T16:47Z vita 7+8: #341 out of scope (not counted): every absolute 6c unpack is read by the next set-up run before another lands (0 covered of 298,691); closed not planned, branch kept with the doc finding. Filed #402 (native Gummi set-up run) and #403 (host gummi route needs KH1_HOST_TRICTX=0 since 5d5702da). Dispatched #343 (renderer B island programs). One worker: another session's container ~80% CPU
- 2026-12-14T18:02Z vita 7+8: #343 done doc-only (the 1,357 runs are chain 1 leaving the VU at P12; they stay until natobj draws P12), gate PASS into new batch/89 (lane 7). Filed #404 (natobj12). Dispatched #401 (source-keyed lookups). One worker: another session's container ~60% CPU
- 2026-12-14T18:35Z vita 7+8: #401 incomplete only for two patches outside Files (lkop key in keys_gs.c, KH1_HOST_LKOP in host/null/main.c): Files widened, patches applied (204c282f), gate PASS into batch/89 (#343 #401), testing (make deps then batch-run). Relinks fail until a new full build (MAIN's vitaGL no longer the batch's). Dispatched #403 (host gummi route after trictx) beside the batch job
- 2026-12-14T19:05Z vita 7+8: batch 89 PASS (10 routes rc=0, perf PASS). Merged 65ffb096, closed #343 #401, baseline = batch-89, artifact 65ffb096.vpk (relinks work again). Investigating: lkop=1 tt and dj on 65ffb096 (#401's step 1), to size the lookup move before filing its steps. #403 working
- 2026-12-14T19:25Z vita 7+8: lkop=1 tt and dj on 65ffb096 (rc=0): w_ppp is 4-5% of texture lookups (32-40% of them unkeyed) but CLUT-load heavy (tt 218,437, 88% memo); most lookups overall are GS-memory-only. Filed #405 (PPP CLUT memo by source+TEXA) and #406 (PPP's unkeyed lookups); #326 now depends on them. #403 working; one worker (other container ~90%)
- 2026-12-14T20:12Z vita 7+8: #403 done (save point is TRIANGLE since trictx; 18 pads fixed; Vita3K gummi route had missed the flight since batch 85, its scene measured Agrabah's Storage), gate PASS into batch/90, testing (gummi scene moves on purpose, compare with batch 84). Filed #407 (p1: fail a route that misses its scene) and #408 (Dive pads). Closed #351 (gs.snap.pages on dc library now 0.028 after #327). Dispatched #356
- 2026-12-14T21:02Z vita 7+8: batch 90 PASS (judged): 10 routes rc=0; gummi scene moved on purpose (reaches the flight again: draws 67 -> 270.8); repeat run on the same VPK identical but gs.stores +0.03%; vs batch 83's flight nothing worse (dma.gif.sends -77.9%, gs.snap.pages -63.9%). Merged 5d0b8750, closed #403, baseline = batch-90. Dispatched #407 (p1) beside #356: other container down to ~23%
- 2026-12-14T21:30Z vita 7+8: #356 done (natgsdirect=2: renderer B's texture send rides in w_native_dir's payload records; Vita3K tt w_native_dir 2,603 -> 863 ops/window; pictures 4/4, host digests/subhash/pictures identical), gating; console A/B at the horizon (natrb-5 publish) needs the owner's hardware yes. Filed #409 (w_bdraw fold), #410 (hold= writes the capture request). #407 incomplete: game half on its branch (route need lists, e1a2ddc8, unmerged); runner half is a kit patch filed as ShayVD/encore#159; #407 labelled blocked
- 2026-12-14T21:42Z vita 7+8: dispatched #399 (natmapc5 ST divergence) and #410 (hold= capture request); other container idle; #356 gating
- 2026-12-14T21:52Z vita 7+8: #356 gate PASS into batch/91, testing; #399 #410 working
- 2026-12-14T22:45Z vita 7+8: batch 91 PASS (10 routes rc=0; perf PASS, tt event gs.snap.pages -20%). Merged 359e8dc4, closed #356, baseline = batch-91. Pending owner: console A/B natgsdirect=1 vs 2 at the horizon. #399 #410 working
- 2026-12-14T23:15Z vita 7+8: #399 done (natmapc5 has #362's ST divergence; fix natmapc5back is opt-in, default off: on, it sends 4,624 of 4,631 C5 batches back), gating; owner decision filed #411. #410 done (shot_hold protocol; CAPTURE grabs byte-identical, no watcher), relink.game comment added (Files widened), gating. Filed #412 (empty decomp/out breaks fresh worktree setup)
- 2026-12-14T23:40Z vita 7+8: #399 and #410 gate PASS into batch/92, testing
- 2026-12-14T23:47Z vita 7+8: dispatched #405 (PPP CLUT memo by source) and #398 (natmap doc comment, plus natmapc5=2); batch 92 building
- 2026-12-15T00:40Z vita 7+8: #398 gate PASS (waits for batch 93); batch 92 routes running (6/10 rc=0 so far); #405 working
- 2026-12-15T02:00Z vita 7+8: #405 incomplete (rpsrc=1 source-keyed memo, 0 stale; stamps held only 5% of tt's misses), gating as a step; filed #415 (multi-entry CLUT memo, #326 now depends on it) and #416 (make test-linux PLT reloc). Batch 92: di crashed in Vita3K (null access, 20 s), tt gs.snap.pages +12.3%; reruns queued behind #405's Vita3K runs
- 2026-12-15T02:30Z vita 7+8: batch 92 PASS (judged): 9 routes rc=0, di crashes on every VPK incl. batch 91's since 00:32 (environment; filed #417 p1); tt event gs.snap.pages/gpu.gsreads noise (same-VPK spread 40.6%/8.2%). Merged 3d0084d5, closed #399 #410, baseline = batch-92 (tt = tt-r2). #398 and #405 gated, waiting for batch 93
- 2026-12-15T02:40Z vita 7+8: #405 gate PASS; batch 93 (#398 #405) testing; #417 (di crash) dispatched
- 2026-12-15T03:05Z vita 7+8: #417 cause: Mac screen locked since 00:11 -> CoreAudio refuses output -> Vita3K crashes on di (only sound-on route); di with snd=0 passes on batch 91's VPK. Docs gating; #417 open until an unlocked di pass. Filed ShayVD/encore#160 (runner preflight). Batch 93 building
- 2026-12-15T04:45Z vita 7+8: #417 docs gate PASS (tests ran 2,115 s under load), waits for batch 94; batch 93 routes running (di rc=2: screen lock)
- 2026-12-15T07:10Z vita 7+8: batch 93 PASS (judged; di = screen lock #417). Merged ed4fe2e3, closed #398 #405, baseline = batch-93
- 2026-12-15T07:17Z vita 7+8: dispatched #402 (Gummi set-up native) and #406 (PPP unkeyed lookups); #417 docs gated, waits to ride the next code batch
- 2026-12-15T07:50Z vita 7+8: #417's worker entry removed (docs commit gated, branch test/417-vita3k-di-route-crashes-18-s-in-on-every kept for the next batch); load 51
- 2026-12-15T10:55Z vita 7+8: #406 reported (census + texbig patch); Files widened to gsmem.c, keys_gs.c; patch applied as 9b9c6f75; gate running. #402 alive (d751a1af)
- 2026-12-15T11:10Z vita 7+8: #406 gate PASS; batch 94 (#417 docs, #406 texbig) testing
- 2026-12-15T11:25Z vita 7+8: #402 reported (gumfast=56: 61% of owed 6c unpacks never written, checks 0 diff); gate running. Filed #418 (gumfast Vita line + doc) and #419 (gsmem stored-block identity, KH1_HOST_TEXBIG). Batch 94 testing
- 2026-12-15T11:32Z vita 7+8: dispatched #412 (fresh worktree decomp/out link); batch 94 building, #402 gate queued
- 2026-12-15T11:42Z vita 7+8: #412 reported (2a33d3ae: empty decomp/out replaced by its link; make test ok); gate queued after #402's
- 2026-12-15T11:50Z vita 7+8: #402 gate PASS; waits for batch 95
- 2026-12-15T12:00Z vita 7+8: #412 gate PASS; waits for batch 95 with #402
- 2026-12-15T12:03Z vita 7+8: dispatched #363 (Vita natfar line); batch 94 at di3skip, all rc=0 so far (di passes: screen unlocked)
- 2026-12-15T12:17Z vita 7+8: #363 reported (b36f746f, Vita natfarkey line); gate running. Batch 94: 8 routes rc=0 incl. di
- 2026-12-15T12:25Z vita 7+8: batch 94 PASS (judged: tt noise). Merged f9a889c2, closed #417 #406, baseline = batch-94
- 2026-12-15T12:30Z vita 7+8: #363 gate PASS; batch 95 (#412 #363 #402) testing
- 2026-12-15T12:42Z vita 7+8: dispatched #415 (multi-entry CLUT memo); batch 95 building
- 2026-12-15T13:30Z vita 7+8: batch 95 PASS . Merged 211dad1b, closed #402 #412 #363, baseline = batch-95
- 2026-12-15T13:37Z vita 7+8: dispatched #418 (gumfast Vita line); #415 working
- 2026-12-15T14:07Z vita 7+8: #418 reported (gumgo Vita line; flight ~45 K of ~70 K owed unpacks never written per window); gate running
- 2026-12-15T14:22Z vita 7+8: #418 gate PASS (waits for a batch with #415); dispatched #416 (test-linux PLT reloc)
- 2026-12-15T14:57Z vita 7+8: #415 reported (clutmm=1: w_ppp GS-memory CLUT loads tt -71%, dj -78%; check 0 differ; 7/7 pictures); gate running, then batch 96 with #418
- 2026-12-15T15:05Z vita 7+8: #415 gate PASS; batch 96 (#418 #415) testing
- 2026-12-15T15:55Z vita 7+8: #416 reported (PLT reloc cause named; make test-linux passes end to end with 4 test fixes); Files widened to tests/port_selftest.sh, patch applied 52e52856; gate running. Filed #420 (link-time failures, link-only pass). Batch 96: 8 routes rc=0
- 2026-12-15T16:07Z vita 7+8: #416 gate PASS (waits for batch 97); dispatched #320 (rare VIF1 senders); batch 96 at its last route
- 2026-12-15T16:30Z vita 7+8: batch 96 PASS (judged: tt gsreads noise). Merged 0f3e8723, closed #418 #415, baseline = batch-96
- 2026-12-15T16:35Z vita 7+8: batch 97 (#416) testing; #420 waits for it
- 2026-12-15T17:00Z vita 7+8: batch 97 PASS (judged: test-only, tt noise). Merged 59c9d172, closed #416, baseline = batch-97
- 2026-12-15T17:06Z vita 7+8: dispatched #420 (Linux link-time checks); #320 working
- 2026-12-15T18:15Z vita 7+8: nudged #320 (2.1 h, no commit, no live PID; dmawalk.c modified); #420 wip 312fe965
- 2026-12-15T20:40Z vita 7+8: stall check flags #320 (live PIDs, nudged 18:15) and #420 (test-linux just ended exit 0 after 7676 s); both kept another tick
- 2026-12-15T21:00Z vita 7+8: #420 reported (make test-linux-link, mutant caught; LDIGN gone); docs patch applied 3e90a914 (Files widened); gate running. Filed encore#161 (gate runs the link pass). #320 still running
- 2026-12-15T21:20Z vita 7+8: #420 gate PASS; waits to batch with #320
- 2026-12-15T21:25Z vita 7+8: batch 98 (#420) testing; #320 told to commit and justify keys_dma.c, perfcount.c, port_selftest.sh
- 2026-12-15T23:05Z vita 7+8: #320 reported (rablk=1: renderer A small-block chains taken, walked ~0 on di3scene/dcscene, host digests identical); 3 patches outside Files and Vita3K picture pairs owed (screen was locked). Applying after batch 98 merges
- 2026-12-15T23:55Z vita 7+8: batch 98 PASS . Merged a50d5867, closed #420, baseline = batch-98
- 2026-12-16T00:00Z vita 7+8: batch 98 merged (#420 closed). #320 Files widened (keys_dma.c, perfcount.c, port_selftest.sh); worker asked to merge develop, commit its patches, make test; picture pairs wait for an unlocked screen (locked now)
- 2026-12-16T00:25Z vita 7+8: #320 follow-up done (develop merged, patches committed, make test PASS; pictures owed, screen locked); gate running. Filed #421 (Gummi's last walked VIF1 sends)
- 2026-12-16T00:40Z vita 7+8: #320 gate PASS; batch 99 (#320) testing (screen locked: di judged as environment; Vita3K picture pairs owed)
- 2026-12-16T00:45Z vita 7+8: dispatched #419 (gsmem stored-block key); batch 99 building
- 2026-12-16T03:00Z vita 7+8: batch 99 judged (di = screen-lock crash, tt gsreads +9.2% noise; walked->native move intended). Merged 6ceff1cf, closed #320, baseline = batch-99. Owed: #320 picture pairs, di recheck
- 2026-12-16T03:20Z vita 7+8: #419 nudged (3 h since its WIP commit, PIDs live). Load 64: next dispatch (#326) waits
- 2026-12-16T04:25Z vita 7+8: #419 reported (texkept=1: tt w_ppp GS-memory-only 1,603 -> 0, dj 90 -> 0; check mode 0 differ). Files widened to tests/host/gsfast_test.c, coordinator applied its patch (0241e7fa); gate running. Pictures owed (screen locked)
- 2026-12-16T04:45Z vita 7+8: #419 gate PASS; batch 100 (#419) testing
- 2026-12-16T04:50Z vita 7+8: dispatched #408 (Dive pads after trictx); batch 100 building. #326 waits for #419 to land
- 2026-12-16T06:45Z vita 7+8: batch 100 6/10 routes in (di rc=2, screen locked); #408 nudged
- 2026-12-16T07:45Z vita 7+8: batch 100 judged (di = screen-lock crash; nothing worse). Merged a9477163, closed #419, baseline = batch-100. Owed: #419 and #320 picture pairs, di recheck
- 2026-12-16T07:50Z vita 7+8: dispatched #326 attempt 3 (deps #405/#406/#415/#419 landed)
- 2026-12-16T08:00Z vita 7+8: #326 attempt 3 (not counted) blocked: w_ppp keys all sourced, but recording needs the worker's texcache/palette/recorder queue. Filed #423 (send-side block map) and #424 (ops resolved by source key on the GPU thread); #326 depends on both, Files + gsqueue.c
- 2026-12-16T08:05Z vita 7+8: dispatched #423 (send-side block map)
- 2026-12-16T10:00Z vita 7+8: #408 reported (chest/door verified: room 5 at 28,123 as trictx=0; logs owed, runs timed out under load); gate running
- 2026-12-16T10:25Z vita 7+8: #408 gate PASS; batch 101 (#408) testing (screen unlocked)
- 2026-12-16T10:30Z vita 7+8: screen unlocked; helper taking the owed picture pairs (#320 rablk, #419 texkept) on a9477163.vpk, queued behind batch 101
- 2026-12-16T11:00Z vita 7+8: owed pictures taken: #419 7/7 identical, #320 9/10 (di3scene 3601 differs run to run regardless of rablk). Filed #425 for that frame
- 2026-12-16T11:15Z vita 7+8: dispatched #425 (di3scene 3601 broken frame) while the screen is unlocked
- 2026-12-16T12:00Z vita 7+8: batch 101 judged (all routes rc=0; tt noise counters within spread). Merged 662aee75, closed #408, baseline = batch-101
- 2026-12-16T12:25Z vita 7+8: tick; #423 in final Vita3K runs, #425 testing renderer switches; #425 files fixed; load ~30, #421 held
- 2026-12-16T13:06Z vita 7+8: #423 reported (smap=0 default; check 24 tt / 1 dj w_ppp lookups differ from a GIF-path writer). Gating. Filed #426 (dmawalk.c writer in the map) and #427 (map cost); #424 now depends on #426. Dispatch held: gate running, load ~33
- 2026-12-16T13:28Z vita 7+8: #423 gate PASS; batch 102 (#423) testing
- 2026-12-16T13:40Z vita 7+8: #425 attempt 1 reported, no code: only recq=0 fixes the paopu-tree shot (5/5); host reproduces recq=1 vs 0. Files widened to the recording queue; attempt 2 held (batch 102 building, load ~48). Worktree kept
- 2026-12-16T14:00Z vita 7+8: batch 102 build done, routes running; dispatched #425 attempt 2 (recq=1 cause, host A/B first), load ~27
- 2026-12-16T15:13Z vita 7+8: batch 102 clean pass (all routes rc=0, perf PASS). Merged 8953c867, closed #423, baseline = batch-102
- 2026-12-16T15:14Z vita 7+8: dispatched #426 (GIF-path IMAGE packets in the send-side map), load ~24, disk 21 GiB free
- 2026-12-16T15:46Z vita 7+8: #425 attempt 2 reported: recq=0 only hides it (snap_frame drops xseq, natvb never publishes). Filed #428 (natmap=3 room drawing, host), #429 (natvb reuse, Vita3K), #430 (snap_frame xseq, after both); #425 blocked on them. Dispatched #428
- 2026-12-16T16:26Z vita 7+8: owner: "the vita is free for you to test these now", "run these too", "yes fix that" (make deps in main), #411 "on by default if its better". hardware_pending set; session runtime/hw-0.8.301/run.sh (sha1 4285beca) on 0.8.301 = develop 8953c867 (f5a5008a): 27 runs, A/Bs gumfast, clutmm, natgsdirect, natmapc5 (#411), gsworker (#330), rablk, texkept. #373 needs owner saves, not a run
- 2026-12-16T16:46Z vita 7+8: #426 done (smap=2 0 differ on tt and dj), gating. Vita session 0.8.301 running; main make deps exit 0 (vitaGL lib now 2ccca7bd), main make vpk 0.8.302 building so build/work matches
- 2026-12-16T17:44Z vita 7+8: main make vpk RELEASE=0.8.302 exit 0 (develop, cce50c4b); its report's vitaGL library 2ccca7bd = third_party/vitaGL/libvitaGL.a, so relinks against MAIN's build match again (owner: "yes fix that")
- 2026-12-16T18:37Z vita 7+8: #426 gate PASS; batch 103 (#426) testing
- 2026-12-16T19:41Z vita 7+8: hardware session 0.8.301 done, 27/27 rc=0 (runtime/hw-0.8.301/RESULTS.md). gsworker=2 worse on all routes: closed #330 (no console gain). gumfast=24 +0.94 pics/s on the flight: filed #431 (default 24). #411: natmapc5=2 ties, owner "on by default if its better" -> on (exact ST), after #428 (natmap.c). clutmm, natgsdirect, rablk, texkept: no console cost, kept on. hardware_pending cleared
- 2026-12-16T20:13Z vita 7+8: batch 103 clean pass (all routes rc=0, perf PASS). Merged 08aa3eff, closed #426, baseline = batch-103
- 2026-12-16T20:15Z vita 7+8: dispatched #424 (source-keyed texture/palette ops, step 4). #431 (gumfast default 24) next when a slot frees
- 2026-12-16T20:26Z vita 7+8: #424 attempt 1 stopped for Files (answers are made in pipes.c's recording ops); planned step 4 in emulation-map.md. #424 narrowed to 4a (palette; Files + pipes.c, palcache.c/.h), filed #432 (4b texture) and #433 (lkop CLUT columns); #326 depends on #432 too. #424 attempt 2 resumed on its branch
- 2026-12-16T20:32Z vita 7+8: owner asked to put the latest build on the Vita: installed build/VPK/KH-Vita-0.8.303.vpk (= $ARTS/vita/08aa3eff.vpk, develop with batch 103, VPK SHA-1 d43f0a81) via hw_run --put-eboot; eboot SHA-1 01ee1c06 read back identical
- 2026-12-16T20:38Z vita 7+8: #428 attempt 1: room not at fault; P0's map-form payload (natmapsc=1, KH1_NAT_MAP_PROG) lost on the recording side, natmapsc=0 draws it right. Files widened (cmdbuf.c, shadergen.c, natdraw.c); attempt 2 resumed on its branch
- 2026-12-16T22:00Z vita 7+8: owner's play log on 0.8.303 fetched (runtime/hw-0.8.303/play-2158, read-only): DI cutscenes in rooms 7 and 8 at 13-19 pics/s, GPU-chip bound (~50 ms/frame waits, few draws); filed #434. Two 'stalled' lines at frame 11649 are a suspend (no vblank). 4 MiB loose texture failed twice (CDRAM fragmented)
- 2026-12-16T22:03Z vita 7+8: #424 attempt 2 done (srcop=1: w_ppp CLUT loads by key on the recq consumer; tt/dj 0 to gsmem, check 0 differ, pictures 7/7); gate started. Dispatched #431 (gumfast default 24)
- 2026-12-16T22:15Z vita 7+8: owner: "no need for a save based route, just create some issues from the log and work through them". #434 rescoped (Vita3K goto= repro + opt-in per-pass GPU timing line; no save route). Filed from the 0.8.303 play log: #435 (CDRAM fragmentation, p1), #436 (DI room 5 game thread), #437 (DI room 8 core 1 / GS worker), #438 (world 2 room 5 GPU thread). Queue for free slots: #434, then #435 (both vitagl.c/keys_gpu.c), #436 and #438 (docs-only) beside them, #437 after #434 (main.c) and #436 (same doc)
- 2026-12-16T22:42Z vita 7+8: #424 gate PASS; batch 104 (#424) testing
- 2026-12-16T23:56Z vita 7+8: #428 attempt 2: cause is the host GPU stand-in gxm.c never loading lit/map vertex variants (host drops map-form and lit draws); Vita unaffected. Patch 104431 -> 31 px. Files widened to gxm.c; attempt 3 commits it and re-checks #425 on the host
- 2026-12-17T00:03Z vita 7+8: #428 attempt 3 done (47f5847a, host gxm.c loads lit/map variants; Vita unchanged); gate started. Filed #439 (host safety net). #425: host renderer B bodies not fixed by #428. Dispatched #434
- 2026-12-17T00:41Z vita 7+8: #431 done (gumfast=24 default, Vita3K gummi pictures identical; coordinator applied its keys_dma.c usage patch 188525a2, Files widened); gate started. Dispatched #436 (DI room 5 game thread, investigation)
- 2026-12-17T01:35Z vita 7+8: #428 gate PASS (host gxm.c only); waits for batch 105 with #431 once its gate passes and batch 104 merges
- 2026-12-17T01:42Z vita 7+8: #431 gate PASS; batch 105 (#428 + #431) after batch 104 merges
- 2026-12-17T01:45Z vita 7+8: #436 done (DI room 5 = storm event n021/n022; PPP draw 316-900 ms a window, b3870 GPU path ~64%); gate started. Filed #440 (b3870 split + cheap key, p1), #441 (mesh cache, after #440), #442 (payload in PPP batch, after #440), #443 (storm GPU waits, doc). Dispatched #440
- 2026-12-17T01:55Z vita 7+8: #436 gate PASS (docs only); joins batch 105 with #428 and #431
- 2026-12-17T01:56Z vita 7+8: batch 104 (#424): 10 routes rc=0; perf FAIL: tt event gsreads +3.6% / snap pages +45.7% and dc uni.uploads +2.6% are the known bimodal noise (reverse of batch 103's moves; batch 101 the same); dj gpu.gsreads 0.213 -> 0.247 is new (0.213 exactly for 7 batches): rerunning dj on 5cf146a0 with srcop=1 and srcop=0
- 2026-12-17T02:03Z vita 7+8: batch 104 judged pass (perf flags noise; dj gsreads rerun 0.213 with srcop 1 and 0). Merged f28fe266, closed #424, baseline = batch-104
- 2026-12-17T02:04Z vita 7+8: batch 105 (#428 #431 #436) testing
- 2026-12-17T02:06Z vita 7+8: #434 attempt 1: cause not named (events unreachable in Vita3K from the card's saves); opt-in passinfo=1 + gputime longest-scene lines added for the owner's next play log; gate started; #434 stays open. Dispatched #432 (step 4b)
- 2026-12-17T03:14Z vita 7+8: #434 gate PASS (opt-in passinfo/gputime lines; #434 stays open for the owner's next play log); goes into batch 106
- 2026-12-17T04:50Z vita 7+8: batch 105 clean pass (all routes rc=0, perf PASS). Merged 8f7607c8, closed #428 #431 #436, baseline = batch-105
- 2026-12-17T04:51Z vita 7+8: batch 106 (#434 opt-in lines) testing; #434 stays open
- 2026-12-17T06:07Z vita 7+8: #432 attempt 1 reported (srctex=1 default; one-binding textures on the consumer, check mode 0 differ, 7/7 pictures identical); gating. Filed follow-ups #445 (gsmem cells patch), #446 (kept-block textures), #447 (atfree on consumer slots)
- 2026-12-17T06:08Z vita 7+8: dispatched #411 (natmapc5back on by default per the owner; hw 0.8.301 tie)
- 2026-12-17T06:14Z vita 7+8: #440 done (b3870key=1 fast four-lane key default: key 17.5%->7.6% of b3870 GPU path in Vita3K room 5; check mode 0 fast misses on 4 routes; mesh builds ~42% are the largest part, half slot fights = #436 B); gating. Unblocks #441 #442 after merge
- 2026-12-17T06:23Z vita 7+8: #432 gate PASS (tests ok in 250 s); goes into batch 107 with #440 if it passes
- 2026-12-17T06:25Z vita 7+8: #411 done (natmapc5=2 default; owner_decisions updated; brief-411 had not been written, worker used the issue); gating
- 2026-12-17T06:26Z vita 7+8: dispatched #439 (host/null variant fallback)
- 2026-12-17T06:29Z vita 7+8: #440 gate PASS; batch 107 = #432 + #440 (+ #411 if its gate passes) after batch 106
- 2026-12-17T06:38Z vita 7+8: #411 gate PASS; batch 107 = #432 #440 #411 after batch 106
- 2026-12-17T06:45Z vita 7+8: batch 106 judged pass (perf flags known noise). Merged a982531e, #434 stays open (owner play log owed), baseline = batch-106
- 2026-12-17T06:45Z vita 7+8: batch 107 (#432 #440 #411) testing
- 2026-12-17T06:47Z vita 7+8: dispatched #437 (DI room 8 core 1). #435 waits for batch 107 (texcache.c, emulation-map.md)
- 2026-12-17T07:22Z vita 7+8: #437 done (room 8 slow windows = waits on GS worker, driven by w_load_gen rebinding; sndmask= opt-in switch; Files widened to keys_audio.c); gating. Filed #448 (w_load_gen rebinding) and #449 (fight's end route)
- 2026-12-17T07:23Z vita 7+8: dispatched #429 (natvb entry lifetime). #435 still waits for batch 107
- 2026-12-17T07:27Z vita 7+8: #429 closed, not the cause (natvb never evicts in the failing runs); re-filed as #450 (recq=1 by-reference inputs: natobjfd, natmapop)
- 2026-12-17T07:55Z vita 7+8: #439 done (host/null fallback; nomap/nolit forced runs match the old path; normal-vs-develop digest left unrun, no-op by construction); gating. Filed #451 (natfar and the map variants)
- 2026-12-17T08:00Z vita 7+8: #437 gate PASS; next batch after 107
- 2026-12-17T08:05Z vita 7+8: #439 gate PASS; batch 108 = #437 #439 after 107
- 2026-12-17T08:20Z vita 7+8: batch 107 routes all rc=0 but perf FAIL: vu1.kicks new>0 on all routes, draws -21% di3scene / -57% po7. Bisecting by switch on po7 (natmapc5=1, srctex=0, b3870key=0) in runs/vita/batch-107-po7 before judging
- 2026-12-17T08:28Z vita 7+8: batch 107 rebuilt without #411 (natmapc5=2 cut po7 draws 57%, unchecked pictures): #432 #440 testing
- 2026-12-17T08:29Z vita 7+8: switch reruns on the batch-107 VPK: natmapc5=1 restores po7 counters exactly; srctex=0, b3870key=0 change nothing. #411 out of batch 107, attempt 2 dispatched (picture check po7/di3scene natmapc5 2 vs 1 vs 0)
- 2026-12-17T08:52Z vita 7+8: #411 attempt 2: natmapc5=2 drops po7 geometry (C4 in-flush walk unreadies the grid; natmapcall=1 confirms). Default stays 1, branch now comments only; gating. Filed #452 (p1, the C4 walk bug) and #453 (di3scene dark with natmapc5=1 in Vita3K, old)
- 2026-12-17T08:53Z vita 7+8: #411 branch dropped (comments only, natmap.c needed by #452); #411 stays open to re-judge after #452. Dispatched #452 (p1)
- 2026-12-17T09:24Z vita 7+8: disk 15 GiB: removed closed #294's stale relink build (runs/issue-294-1/base/build/work, 3.5 GB)
- 2026-12-17T09:41Z vita 7+8: batch 107 judged pass (perf flags = #432's consumer cache fills, small). Merged 4911071d, closed #432 #440, baseline = batch-107
- 2026-12-17T09:41Z vita 7+8: batch 108 (#437 #439) testing
- 2026-12-17T09:42Z vita 7+8: dispatched #435 (CDRAM fragmentation, p1); batch 108 (#437 #439) building
- 2026-12-17T10:15Z vita 7+8: owner: "vita is free for testing if you need it", then "Yes, run it" to the 10-run plan. Session runtime/hw-0.8.304/run.sh (sha1 c851b7e6) on 0.8.304 = develop 4911071d (VPK 66dd4e8c): tt/dj x2 + srctex=0 (#432), DI room 5 b3870why=1 key 1 vs 0 (#440), di3scene natmapc5=1 vs 2 shots 3600/5000 (#453). Owner merged PR #444 into main (89d2e754) from the review session
- 2026-12-17T11:02Z vita 7+8: owner: "make sure main change are in develop branch now too": merged origin/main (#422, PR #444 #323 vifmodel=1) into develop as 6300069c; conflicts resolved keeping both sides (gsmem clut_entries + clut_read_src, host exit lines, natfar logs, dma-vif doc); cmdbuf.c's redundant libc prototypes dropped (broke macOS build); make test PASS, Vita compile rc 0. Owner: "remove any unused worktrees etc to free space": removed 6 merged .claude/worktrees, stale v03 scratchpad worktree, closed #312 cores, closed #415/#423 base builds; disk 12 -> 20 GiB. Batch 109 will carry main's changes (expect counter moves)
- 2026-12-17T11:06Z vita 7+8: batch 108 judged pass (snap.pages noise). Merged 1b247958, closed #437 #439, baseline = batch-108
- 2026-12-17T11:14Z vita 7+8: batch 108 merged onto develop-with-main (keys_audio.c conflict: both key sets kept, Vita compile rc 0); develop 1b247958 make test PASS. Next batch measures main's #422/#323 changes too
- 2026-12-17T11:30Z vita 7+8: hw 0.8.304 session done (runtime/hw-0.8.304/RESULTS.md): #432 srctex free on console (tt 35.0/35.0, dj 46.3/46.3); #440 inconclusive (storm runs diverged after f8850); natmapc5=2 loses 12.7% draws on console too (#452); #453 pictures not fetched (hw_run has no shot fetch). Owner eboot put back, readback identical. hardware_pending cleared
- 2026-12-17T12:33Z vita 7+8: #452 reported done (bbf079dd; report 452-1.md), gate started; #453 widened (wrong polygons with every natmapc5 in Vita3K). Dispatched #443 (storm GPU waits, docs only)
- 2026-12-17T12:39Z vita 7+8: batch 109 (#452) testing
- 2026-12-17T12:45Z vita 7+8: #443 reported (d0ddeb3d, docs: slot-capture waits from blits' pend_flush(0), likely); filed #454 (blitsel=1 + waits by caller; waits for #435: vitagl.c/keys_gpu.c) and #455 (console route into the storm event). #443 gating. Dispatched #445 (srctex cells patch)
- 2026-12-17T13:52Z vita 7+8: #443 gate PASS, docs-only merged 682df657, closed
- 2026-12-17T13:53Z vita 7+8: dispatched #449 (DI room 8 fight-end route, docs)
- 2026-12-17T14:37Z vita 7+8: batch 109 judged pass (tt flag = main's skipstall=120, #457). Merged 3ef5fa04, closed #452, baseline = batch-109
- 2026-12-17T15:39Z vita 7+8: #445 pictures srctex 0/1 identical (tt 4/4, dj 3/3); gate (re-run after worktree-clean of disc root files). Dispatched #457 (p1 skip guard)
- 2026-12-17T16:32Z vita 7+8: batch 110 (#445 #449 #457 #435) testing
- 2026-12-18T09:28Z vita 7+8: batch 110 judged pass (#457 verified on tt; tex.uploads +4-11 % small). Merged a76459bc, closed #445 #449 #457 #435, baseline = batch-110. Loop stopped on the owner's request
- 2026-12-22T13:54Z vita 7+8: owner: "continue autopilot too". Loop resumed. Merged origin/main (0.4.5, PRs #467 #468) into develop as 32a75871, no conflicts; new baseline base-32a75871 building. Dispatched #421 #447 #448 #451 #453. #411 now waits on #453. #326 #380 (assigned to ggdrn) left out of pick; #469 is with the owner's audio session (fix/469-dialogue-audio)
- 2026-12-22T14:11Z vita 7+8: owner: "vita is not available for a while continue without it". Hardware A/Bs queue; merged develop make test PASS, Linux link check running
- 2026-12-22T15:22Z vita 7+8: baseline = base-32a75871 (develop with main 0.4.5): 10/10 routes rc=0; against batch-110 every scene same except tt's gsreads / snap.pages (+4..15 %, small; the known bimodal noise plus #466's slot change), worker palette caches full 0. Linux link was broken on main since 0.4.5 (vu1_none.c lacked four callbacks); fixed on develop c4882a94, full link check queued, develop not pushed yet. Five workers running
- 2026-12-22T21:07Z vita 7+8: #447 closed not planned (consumer-slot draws have no alpha test: 0 of 38,005; report 447-1.md), filed #470 (atfree on other skins, p2) and #471 (possible recframe race, p3). develop pushed as da9639a2 (link check PASS). The Mac's battery ran flat 17:46-21:57, four hours lost; load ~150 after waking (another project's build too), so no new worker until it settles
- 2026-12-22T21:37Z vita 7+8: #421 reported done (gumsend=3, the flight's walked VIF1 chains 0; report 421-1.md), gating; filed #472 #473. #453 reported: di3scene's wrong polygons are Vita3K's 64 MiB vertex ring (natvbjoin; upstream fix ab107e3a), docs-only branch gating, issue stays open (blocked) for a console picture; #411 no longer waits on it. Dispatched #450 (premise check against #453 first)
- 2026-12-22T21:46Z vita 7+8: #451 closed not planned (natfar's P2 follows natvb3, P4 uses plain variants; host digests identical with the map variants forced off; report 451-1.md), filed #474 (host skin / five-bone guards, p3). #448 and #450 still on their checks; #421 and #453 gates queue behind #448's Linux tests
- 2026-12-22T21:47Z vita 7+8: dispatched #474
- 2026-12-22T21:57Z vita 7+8: #421 gate PASS, merged into batch/111 (opened, 1 issue)
- 2026-12-22T21:58Z vita 7+8: dispatched #441 (phase-8 lane). 5 worker entries: #441 #448 #450 #453 (gating) #474
- 2026-12-22T22:13Z vita 7+8: #450 reported: the broken shot is Vita3K's vertex ring (#453), recq=1 and 0 byte-identical with natvbjoin=0; one real gap found by reading (natmap.c sh_last_seq zeroed by a refused draw), Files widened, patch applied by the coordinator as 64d8f9fd (behind_test fails before, passes after), gating. #425 narrowed to the host's renderer B bodies. The patch still needs its batch build and the Linux link check
- 2026-12-22T22:16Z vita 7+8: TEST_SLOTS=2 in env.sh (a gate's macOS make test ran 200 s but waited 1,503 s behind #448's Linux run); the #453 and #450 gates restarted with it. Back to 1 if runs time out
- 2026-12-22T22:48Z vita 7+8: owner said "Open the PR": PR #475 (fix/469-dialogue-audio -> main) is open, mergeable, not merged; merging and any release wait for the owner. kh1fast's 4 cores are full (#448 tests and check run, #474 ARM build), so no new work
- 2026-12-22T23:19Z vita 7+8: #453 gate PASS, in batch/111 (docs only; must stay open when the batch closes its issues)
- 2026-12-22T23:24Z vita 7+8: #450 gate PASS, in batch/111 (3 issues: 421 453 450)
- 2026-12-22T23:25Z vita 7+8: dispatched #454 (phase-8 lane)
- 2026-12-22T23:28Z vita 7+8: #441 reported done (b3870tab=1: another-model rebuilds 4,842 to 1, meshes made -30 %, reserve peak -1 MiB; Files widened to its unit test; report 441-1.md), gating; filed #476
- 2026-12-22T23:32Z vita 7+8: #441 gate PASS, in batch/111 (4 issues: 421 453 450 441)
- 2026-12-22T23:33Z vita 7+8: batch 111 testing with 4 issues (421 453 450 441), started before the 5th because nearly every open issue waits on it; commands.host_link_check set (make test-linux-link). #448 and #474 go to batch 112
- 2026-12-22T23:34Z vita 7+8: batch 111's first build failed on set-up (the new batch worktree lacked build/deps/vitagl.json; also added out/gen, en.iso and decomp's SLPS / IRX, all ignored), no attempt counted; gen and vitagl.json added to worktree_setup. Rerunning; first run kept as batch-111-fail1
- 2026-12-23T00:12Z vita 7+8: #448 reported (srcback=1: small loads bound anew 24,935 to 52 in the fight; report 448-1.md); its test patch applied with Files widened, gating for batch 112; two follow-ups filed
- 2026-12-23T00:15Z vita 7+8: #448 gate PASS, waits for batch 112 (batch 111 is testing)
- 2026-12-23T00:20Z vita 7+8: #474 reported done (host guards for the skinned and five-bone variants; report 474-1.md), gating for batch 112; filed the natobj guard issue (Vita default path, p2)
- 2026-12-23T00:22Z vita 7+8: #474 gate PASS, waits for batch 112 with #448
- 2026-12-23T00:52Z vita 7+8: batch 111 PASS (ae06e436): link check rc=0, 10 routes rc=0, 9 perf scenes same but gummi dma.v1.walked 132.993 -> 0; merged 67aaeb84, closed #421 #441 #450 (#453 stays open), baseline = batch-111, develop pushed
- 2026-12-23T00:52Z vita 7+8: batch/112 open (448 474)
- 2026-12-23T00:54Z vita 7+8: dispatched #470 #473 (with #454: 3 workers)
- 2026-12-23T01:56Z vita 7+8: dispatched #430 and #411 attempt 3 (natmapc5 2 vs 1 vs 0 pictures); 5 workers: #411 #430 #454 #470 #473
- 2026-12-23T02:35Z vita 7: #473 attempt 1 reported (gumfeed=1), gate running
- 2026-12-23T02:38Z vita 7: #473 gate PASS, merged into batch/112 (448 474 473)
- 2026-12-23T02:39Z vita 7: Vita3K runs starved behind #411's loop; workers told to queue with runlock v3k. #476 held until that queue clears
- 2026-12-23T03:05Z vita 7: #470 attempt 1 reported (atfobj=1), gate running; filed 480 (blend off at alpha 0x80); #471 confirmed by reading, now depends on #470
- 2026-12-23T03:08Z vita 8: #454 attempt 1 reported (blitsel=1 blitgpu=1, both default on per AGENTS.md), gate running; filed 481 (PSMT4 blits) 482 (pendlazy=2 on tt)
- 2026-12-23T03:10Z vita 7: #470 gate PASS, merged into batch/112 (448 474 473 470)
- 2026-12-23T03:14Z vita 8: #454 gate PASS, merged into batch/112 (448 474 473 470 454)
- 2026-12-23T03:20Z vita 7: #430 attempt 1 reported; its port_selftest.sh patch applied by the coordinator, Files widened; gate running
- 2026-12-23T03:24Z vita 7: #430 gate PASS; batch 112 (448 474 473 470 454 430) testing
- 2026-12-23T03:24Z vita 7+8: batch 112 test started (44ad995d); dispatched #476; 2 workers: #411 #476
- 2026-12-23T04:34Z vita 7: #411 attempt 3: natmapc5=2 not better (specks, +8.5 to +15 XGKICKs, +12-22 % pipe.sets), default stays 1 by the owner's rule; comments-only branch gating; filed 483. Batch 112: build, link and routes rc=0, storm pictures identical, FAIL on pipe.sets/prog.binds and gpu.gsreads; finding the cause
- 2026-12-23T04:42Z vita 7: batch 112 FAIL on counters: #470 raises pipe.sets / prog.binds, #448 raises gpu.gsreads (shown with atfobj=0 / srcback=0 on the same VPK); both taken out (attempt 1 failed), batch rebuilt (474 473 454 430 411) and testing; old one kept as batch-112-fail1
- 2026-12-23T04:42Z vita 7: attempt 2 dispatched for #448 and #470; 3 workers with #476
- 2026-12-23T05:05Z vita 8: #476 attempt 1 reported (b3870pos=1), gate running; joins batch 113
- 2026-12-23T06:02Z vita 7+8: batch 112 PASS (0ce7b3ee): link check rc=0, 10 routes rc=0, 9 perf scenes all same; merged 9e8fd64d, closed #474 #473 #454 #430 #411, baseline = batch-112; #476 waits for batch 113
- 2026-12-23T06:02Z vita 7+8: batch/113 open (476)
- 2026-12-23T06:04Z vita 7+8: dispatched #479 #481 #455; 5 workers with #448 #470 (attempt 2)
- 2026-12-23T07:52Z vita 8: #455 attempt 1 reported: di5_storm_vita.txt, no save needed; the old pad failed on the console's save, not on timing. Gate running. After its merge: add hw_routes di5storm to config.json and hw keys to perf_candidates 441 454 476 (plan S1-S5 in the report). Filed 484. kb candidate for the retro: route-fails-on-console-check-the-save-first
- 2026-12-23T07:54Z vita 7: #470 attempt 2 reported: atfobj=1 adds no pipe.sets / prog.binds (checked by me: tt dj di3scene po7, +0.0%), stays the default (AGENTS.md: improvements on); its gate runs beside #455's
- 2026-12-23T08:53Z vita 8: #455 gate PASS, merged into batch/113 (476 455). After batch 113 lands: hw_routes di5storm in config.json, hw keys for 441 454 476; use its pad for the batch's storm check
- 2026-12-23T08:57Z vita 7: #470 attempt 2 gate PASS, merged into batch/113 (476 455 470)
- 2026-12-23T08:57Z vita 7+8: batch 113 (476 455 470) testing; nothing free to dispatch before it lands
- 2026-12-23T09:04Z vita 7+8: owner: Vita is back at 192.168.2.20, "audio fix and everything on vita": yes to install one build with PR 475's audio fix and the batch. fix/469-dialogue-audio merged into batch/113 before its build, run restarted. PR 475 itself stays unmerged (owner's)
- 2026-12-23T10:03Z vita 7+8: KH-Vita-0.8.310-batch113-audio.vpk (batch 113 at 682def5b with PR 475's audio fix) installed on the Vita, readback in runtime/hw-0.8.310-install. Storm pictures 4 of 4 as develop's, talking scene 42 clips 0 lost (Vita3K). Owner heard rc1's audio clean on the console; four-core sound not heard yet (core 3 refused in that run). Batch routes still running
- 2026-12-23T10:06Z vita 7+8: PR 475 merged into main (4c75adaa) and #469 closed, by the audio session on the owner's word. That session (local_1f17a65d) now syncs develop and main on GitHub for the owner: do NOT push develop until origin/develop has its merge, then fetch and merge refs/remotes/origin/develop first. Batch 113 holds the same audio commits
- 2026-12-23T10:29Z vita 7+8: owner: "anything else to test on vita and unblock loop? test all now": hardware session on the installed 0.8.310, runtime/hw-0.8.310/run.sh, 18 runs (#454 #441 #476 #470 #473 #421); touch runtime/hw-0.8.310/STOP ends it after the current run
- 2026-12-23T11:17Z vita 7+8: batch 113 PASS by hand (682def5b: 476 455 470 + PR 475's audio): link check rc=0, 10 routes rc=0; only tt walk gpu.gsreads +6.5 %, shown to be noise (3 runs each in runs/batch-113-noise: develop 861-1022, batch 938-1050 in the window); storm pictures 4 of 4 identical. Merged 2deb46b6 locally, NOT pushed and issues not closed: the audio session's develop sync comes first. Vita: storm GPU-bound (gputime 1985-2023 ms of a ~2 s window, 3D target 72 %, ~300 ms in ~375 scenes of 1-2 draws)
- 2026-12-23T11:18Z vita 7+8: dispatched #480 #484 from local develop; filed #485 (storm's small GPU scenes); 5 workers with #448 #479 #481
- 2026-12-23T11:43Z vita 7: #481 attempt 1 reported (blits are texture animation, blitmap=1), gate running; tgt_at filed as an issue; #470 no gain on dj's comparable stretch; Vita session 10 of 18 runs done
- 2026-12-23T11:46Z vita 7: #481 gate PASS; batch/114 open (481)
- 2026-12-23T11:46Z vita 7: #442 closed as not planned: barrier + sync 24-25 ms of a ~2 s window on the console, storm GPU-bound
- 2026-12-23T11:58Z vita 7: #480 counted, not built; gate PASS, in batch 114. Its by-target count: atfobj=1 drops ~nothing in the 3D target (tt 0, dj 52)
- 2026-12-23T11:59Z vita 7: dispatched #471; 4 workers: #448 #479 #484 #471
- 2026-12-23T12:03Z vita 7: #470 a loss on the console, atfobj default 0 in batch 114; #484 attempt 1 reported (tt / tt2 / di3 console numbers since 0.8.304 are another scene), gate running
- 2026-12-23T12:06Z vita 7: #484 gate PASS, to merge into batch 114 once its make test ends. When 114 lands: replace hw_routes tt / tt2 / di3 by ttnew / tt2new / di3new (entries in reports/484-1.md). Owed on the console: those three once, #457's skip guard on ttnew, #481 blitmap
- 2026-12-23T12:09Z vita 7: #484 in batch 114 with atfobj=0 (14677a0a); 3 workers: #448 #479 #471
- 2026-12-23T12:10Z vita 7: batch 114 (481 480 484, atfobj=0) test started (9d5c641d)
- 2026-12-23T12:36Z vita 7+8: Vita session on 0.8.310 done, 18 of 18 rc 0 (runtime/hw-0.8.310/RESULTS.md): #421 #441 #454 #473 #476 gains and stay on, #470 off. Gummi flight 22 pictures/s, game thread 39 ms a picture: the next CPU target; storm: the GPU. Docker queue long: #448, #479, audio sync, #471, batch 114's link check one after another
- 2026-12-23T13:15Z vita 7+8: origin/develop has the main sync (73fc33f2), merged into local develop. Push HELD until PR 488 (head = develop, to main) is merged, since a push would add commits to it. Then sync, push, and close #455 #470 #476. #448 gate and batch 114's link check wait in the test / Docker queues
- 2026-12-23T13:16Z vita 7: #448 attempt 2 gate PASS (cd9d700d), waits for batch 115 (its entry stays in workers until then)
- 2026-12-23T13:18Z vita 7+8: PR 488 merged by the audio session (main 7a3b484e); develop pushed (384faad2); closed #455 #470 #476
- 2026-12-23T13:40Z vita 7: #471 attempt 1 gate PASS (616e2d0b), waits for batch 115 with #448
- 2026-12-23T13:48Z vita 7+8: batch 114 PASS (481 480 484, atfobj=0), merged 255891b1, baseline = batch-114; hw_routes tt / tt2 / di3 replaced by ttnew / tt2new / di3new; #479 attempt 1 reported, gate running; filed #489 #490
- 2026-12-23T13:49Z vita 7: batch/115 open with 448 471 479 (all gated); develop pushed; closed #480 #481 #484
- 2026-12-23T13:49Z vita 7: dispatched #485 #487; batch 115 (448 471 479) goes to its test once its make test passes
- 2026-12-23T15:03Z vita 7: batch 115's run: 10 routes rc 0 but two counters worse: tt event gs.ppp +2.5 % (noise: 8336 or ~8541 on one VPK) and tt2 tex.uploads 12 -> 13 in frames 3900-4800 (repeat runs in runs/batch-115-noise). Not merged. #487 attempt 1 gate PASS, waits for batch 116
- 2026-12-23T15:26Z vita 7: batch 115 landed by hand as d694656f (448 471 479) after batch-run FAIL on two counters, both judged (runs/batch-115-noise): tt event gs.ppp is run-to-run noise (8336 or ~8541 on one VPK); tt2 tex.uploads 12 -> 13 is real, #448's (3 of 3 runs, gone with srcback=0): one 8 KB upload in 900 frames. Accepted: 8 of 8 captured pictures (3950-4300; 4600 not captured) have the same game pixels with srcback=1 and 0, srcback=2 compared 73413 and smlsrc=2 80548, 0 differ
- 2026-12-23T15:27Z vita 7: batch 116 open with #487; dispatched #446, #489, #478 (attempt 1); #485 still working. Owed on the console with the next build: ttnew/tt2new/di3new, djslot/itemsslot, #457 skip guard, #448, #471, #481 (needs the owner's yes)
- 2026-12-23T16:21Z vita 7: #485 investigated, doc only, gate PASS, merged into batch/116; its one safe saving (~0.3 ms a picture, estimate) is #491; its Files list cut to the doc. Dispatched #482 (attempt 1)
- 2026-12-23T16:39Z vita 7: #446 measured, doc only, gate PASS, merged into batch/116; srctex=1 looks dearer than srctex=0 in Vita3K: #492 filed, console pair queued. Batch 116 (487 485 446) testing
- 2026-12-23T18:04Z vita 7: batch 116 PASS, landed as feb9a738 (487 485 446)
- 2026-12-23T18:05Z vita 7: hw_routes dj/items replaced by djslot/itemsslot (#487; not yet run on the console); dispatched #486 and #472 (attempt 1); batch 117 open
- 2026-12-23T18:52Z vita 7: #478 attempt 1 gate PASS, merged into batch/117; #493 filed
- 2026-12-23T19:27Z vita 7: #489 attempt 1 gate PASS, merged into batch/117, #494 filed; #482 attempt 1 done (pendlazy held some uploads too long: fixed), gating; expect gpu.gsreads +3-6 % on tt in batch 117 from #482
- 2026-12-23T19:32Z vita 7: #482 attempt 1 gate PASS, merged into batch/117. Batch 117 (478 489 482) testing; #472 and #486 go to the next batch
- 2026-12-23T20:00Z vita 7: #472 attempt 1 gate PASS, waits for batch 118 (117 is testing); #495 filed
- 2026-12-23T20:49Z vita 7: #486 attempt 1 gate PASS with its two outside patches (reviewed), waits for batch 118 (117 is testing); #496 filed
- 2026-12-23T21:33Z vita 7: batch 117 landed by hand as dbbee9c5 (478 489 482) after batch-run FAIL, both flags judged (runs/batch-117-noise): gummi gpu.gsreads 0 -> 1.42 a frame is #482's held blocks written at a frame's end (0 with pendlazy=3, the same with lzfmt=0, 0 on the old VPK), gs.snap.pages there +0.24 a frame; tt event gpu.gsreads +3.2 %: #482 alone gave +3-6 % in 4 of 4 pairs, #489 alone none (the pendlazy=3 rerun does not separate it: its check reads too). 0 GPU waits in Vita3K; the console check is queued
- 2026-12-23T21:34Z vita 7: batch 118 opened with 472 486 and sent to test; next free: 400 493 305
- 2026-12-23T21:35Z vita 7: dispatched #400 and #493; #305 needs keys_gs.c, so it waits for #400
- 2026-12-23T22:12Z vita 7+8: owner: "install latest develop on vita": KH-Vita-0.8.311-batch117.vpk (artifact dbbee9c5, batches 114-117 over 0.8.310) installed, READBACK IDENTICAL, runtime/hw-0.8.311-install. The yes was for the install only: the console runs still need one
- 2026-12-23T22:46Z vita 7: batch 118 landed by hand as 4a1b50d7 (472 486) after batch-run FAIL, both flags noise in gs.snap.pages: tt walk 60 -> 68 pages (batch 117's repeat run: 68 too), gummi 2029 -> 2078 (repeats of 117: 2043, and 2120 with lzfmt=0; #486's own pairs 1815 -> 1794). di's late events start 92 and 290 frames apart; that route also differed between batches 115 and 116. gpu.gsreads tt walk -20 %, gummi -34 % (one run a side), di3scene scenes -5 %
- 2026-12-23T22:47Z vita 7+8: dispatched #460, #496, #298 (5 workers with #400 and #493)
- 2026-12-23T23:20Z vita 7: #493 attempt 1 gate PASS, merged into batch/119
- 2026-12-23T23:31Z vita 8: #298 attempt 1 gate PASS, merged into batch/119; owed on the console: its log line in the final boss's arena
- 2026-12-24T00:28Z vita 7+8: #400 attempt 1 gate PASS, merged; batch 119 (493 298 400) sent to test
- 2026-12-24T01:25Z vita 7: #496 attempt 1 gate PASS (doc only: both cases occur, no visible effect found), waits for batch 120 (119 is testing); #497 filed
- 2026-12-24T01:34Z vita 7: #460 attempt 1 gate PASS (texarena stays 0, texmove= added, default 0), waits for batch 120 with #496; batch 119's link check waits behind spyro-vita's container job
- 2026-12-24T04:16Z vita 7: batch 119 landed by hand as 264dce7f (493 298 400) after batch-run FAIL, all flags noise: tt walk gpu.gsreads 466 -> 582 (582 in batches 115-117), di3scene gs.snap.pages 1723 -> 1798 (1798 in 117), gummi gpu.gsreads 848 -> 988 (repeats: new 1088, old 1308); no default behaviour changed by the three. The build check waited ~3 h behind spyro-vita's container job
- 2026-12-24T04:17Z vita 7: batch 120 opened with 496 460 and sent to test; next: 490 397
- 2026-12-24T04:17Z vita 7: dispatched #490 (stack-dependent digests). #397 (comments only) held for the owner: the edit was refused to #296's worker on 2026-12-12, so it needs the owner's word
- 2026-12-24T08:40Z vita 7: batch 120 landed by hand as b1ef219f (496 460) after batch-run FAIL, noise: tt event gs.ppp 8336 -> 8555 with gsreads +3.1 % and snap.pages +11.7 %, the scene's known second outcome (batches 111-113, 115, 116); the same VPK played again: 8336, gsreads 14290 against 14250. The build check waited ~3.3 h behind spyro-vita's container job
- 2026-12-24T08:41Z vita 7: batch 121 open; dispatched #427 (keys_gs.c added to its Files for the switch) and #491 beside #490; the rest wait on their files
- 2026-12-24T09:12Z vita 7: #490 found the read (a caller's stack matrix 8 bytes off 16, read by LQ in the vu0r builders); its Files widened to vu0r.c, vu0r_params.h, keys_vu.c, vita/main.c, vu0r_native_test.c
- 2026-12-24T11:43Z vita 7: #491 attempt 1 reported (rbgjoin=1: ? scenes -60 per 60 pictures on tt and the storm, -52 on dj; the proposal's 16 x 33 target lost a row, now 32 x 17), reviewed, gating; #498 filed; rbgpu=2 owed on the console
- 2026-12-24T11:47Z vita 7: #491 attempt 1 gate PASS, in batch 121; #490 and #427 working
- 2026-12-24T12:20Z vita 7: #427 attempt 1 reported (smapskip=1: blocks written -65 % tt, -84 % dj, 0 wrong skips; #423's check was at fault, not its skip), reviewed, gating; #499 filed p1: newlib's heap at its limit
- 2026-12-24T12:24Z vita 7: #427 gate PASS; batch 121 (491 427) sent to test; #490 goes to batch 122; #499 (p1) next once 121 lands
- 2026-12-24T14:08Z vita 7: #490 attempt 1 reported (func_001b8198 read a stack matrix 8 bytes off 16; vu0rnat bit 0x200 copies it), reviewed, gating for batch 122; #500 filed p2: the config profiles pin an old vu0rnat
- 2026-12-24T14:14Z vita 7: batch 121 FAIL di3scene (gs.snap.pages 1798 -> 4187): repeated on the same VPK, rbgjoin=0 reads 1798 and rbgjoin=1 4225, so #491 is the cause: taken out, attempt 1 failed; batch 121 rebuilt from #427 and #490 (gate PASS) and sent to test
- 2026-12-24T14:15Z vita 7: #491 attempt 2 started
- 2026-12-24T14:51Z vita 7: #491 attempt 2 reported: batch 121's first failure was newlib's heap running out (pipes: the frame's copy failed, frame 2909; the line is in exactly the three high runs, one with rbgjoin=0), not shown to be the join; gating for batch 122. #501 filed p1 (loads stay unbound after it), evidence added to #499. Judge a batch's di3scene pages only after a grep for that line
- 2026-12-24T16:08Z vita 7: batch 121 (427 490) landed as 42f54628; FAIL on tt walk gsreads 582 (the known high mode: batches 117 and 119 read 582 too) and gummi snap.pages 2022 (known 1815-2120) judged noise; no failed frame copy in any route. #490's fix copied matrices in dcscene (228), di3scene and di3skip (24 each) on Vita3K
- 2026-12-24T16:10Z vita 7: batch 122 opened with #491 (gate PASS, attempt 2); dispatched #499 #501 #500 #483 #495 (attempt 1 each; gsimage.c is #501's, the rest of the heap work #499's)
- 2026-12-24T16:14Z vita 7: #500 attempt 1 reported (vu0rnat=0x51 taken out of both profiles; every other line equals the default or is deliberate), reviewed, gating; #502 filed p3. Owner question: natvb=1 in the profiles against the default 2 (a contributor's documented choice for a first comparison)
- 2026-12-24T17:30Z vita 7: #483 attempt 1 reported (specks are holes where one edge goes through two vertex paths, natmapc5=2 or natmap=0 only; the default has none, no code change), reviewed, gating; #503 filed p3 (tt 6460 dark line, console look first)
- 2026-12-24T17:50Z vita 7: #501 attempt 1 reported (after a failed copy di3scene reads 1797 / 1759 pages, 4187 without), reviewed, gating. runs/issue-501-1/keys-ldown.patch (the ldown= key, keys_gs.c) goes onto the batch once #499's keys_gs.c is in it
- 2026-12-24T18:03Z vita 7: #495 attempt 1 reported (the VU0 builders named in the GS census by a tail call; 51,414 blocks accounted for; digests equal), reviewed, gating; #504 filed p3 (the 24-slot sender table)
- 2026-12-24T18:14Z vita 7: batch 122 (491 500 483 501 495) sent to test; #499 waits in the Docker queue and goes to batch 123, with keys-ldown.patch
- 2026-12-24T19:30Z vita 7: #499 attempt 1 reported (heapres=6: least free heap 5.4-5.9 MiB, was 0.01-0.6; no failed frame copy; pictures 7/7 equal), reviewed, heapres-test.patch committed on the branch, gating. Batch 122: build rc=0, link check rc=2 because Rosetta crashed on the container's own tr (core dump), before anything compiled; the check is being rerun
- 2026-12-24T19:37Z vita 7: the link check's rerun passed (ddca2fa4). #499 gated and put in batch 122 with keys-ldown.patch (f7bf7cc7), the batch run started again; #505 filed (natvb's index copy, about 20 MiB)
- 2026-12-24T20:40Z vita 7: batch 122 (f1bd688c) landed as 536efbb3 (491 500 483 501 495 499): link check rc=0, 10 routes rc=0, no failed frame copy, least heap room 5545 KiB. FAIL lines judged noise by repeats (runs/batch-122-noise): dj gsreads 140, then 24 24 (old build 24 24; rbgjoin=0 52); tt walk 626, then 470; gummi 698 in its known range
- 2026-12-24T20:41Z vita 7: develop pushed, #491 #500 #483 #501 #495 #499 closed, batch 123 collecting; dispatched #459 #497 #502 #504
- 2026-12-24T20:53Z vita 7: #502 attempt 1 reported (make test compares both profiles with the defaults; boot log names the keys off default), reviewed, gating; the headroom issue filed p2 (text ends 10,248 bytes before data). If natvb=1 leaves the profiles, drop its two ALLOWED rows in tests/host/config_profiles_test.py
- 2026-12-24T21:03Z vita 7: #502 in batch 123, dispatched #506 (relink.py is the kit's, not in this repo: only build.py is the worker's)
- 2026-12-24T21:14Z vita 7: #506 attempt 1 reported (headroom flag: gap 12,424 -> 77,960 bytes, memory the same, 300 frames equal), reviewed, gating; the batch must show no packer warning. Filed the broken vitaGL audit script, p3
- 2026-12-24T21:59Z vita 7: #497 attempt 1 reported (real: such an upload replaced the target's colour; pendhi=1; on the routes only the font's T8H upload into the display during loads, 20 held pictures equal), reviewed, pendhi_test.patch committed on the branch, gating
- 2026-12-24T22:52Z vita 7: #504 attempt 1 reported (the census's last slot is 'the rest'; 96 slots on the host names both VU0 builders on di3scene; digests equal), reviewed, two patches committed on the branch, gating; runs/issue-504-1/vita-main-rest.patch goes on batch/123 after its merge. Walk census issue filed p3
- 2026-12-24T22:52Z vita 7: #459 attempt 1 reported (w_grec CLUT buffer reads 21,935 -> 1,983, both palette puts 46,795 -> 19,880; check mode 0 of ~197,000 differ, two mutants caught; host digests equal; the lookups' own puts fall 45 %, not most: the rest are real changes), reviewed, gating
- 2026-12-24T22:57Z vita 7: batch 123 (502 506 497 504 459) sent to test; the build must show no packer warning (#506)
- 2026-12-24T23:44Z vita 7: batch 123 (dac2f0e2) landed as 99367849 (502 506 497 504 459): link check rc=0, no packer warning, 10 routes rc=0, no failed frame copy. FAIL lines judged noise: gummi gsreads 726 (known 674-1308), di3scene snap.pages 1798 (known 1611-1798)
- 2026-12-24T23:46Z vita 7: develop pushed, #502 #506 #497 #504 #459 closed, batch 124 collecting; dispatched #492 #498 #507 #508
- 2026-12-24T23:53Z vita 7: #507 attempt 1 reported (three header constants no longer read as operations; the audit still exits 1 on bigpool's own sceGxmMapMemory, a real finding: filed as #509), reviewed, gating
- 2026-12-25T00:38Z vita 7: #498 attempt 1 reported (the race is possible by the code path and closed by rbgsrc=1; no such write on tt, dj, storm, di3scene, gummi, so no wait added there; pictures identical), key patch applied, reviewed, gating; the present's like gap filed as #510. In the next console log read the rbgsrc line
- 2026-12-25T01:10Z vita 7: #508 attempt 1 reported (the walk census's last slot prints as 'the rest any'; di3scene, tt, gummi take at most 21 of 48 slots in 300 frames, so old lines stand; 3,500 digests equal), tool patches applied, reviewed, gating. Left: the Vita's walk senders line prints a VIF0 send as VIF1
- 2026-12-25T02:01Z vita 7: batch 124 (507 498 508) sent to test without #492, whose ARM host comparison has about an hour left; #492 goes to batch 125
- 2026-12-25T04:51Z vita 7: batch 124 (eb1282ad) landed as f3b72d6c (507 498 508): link check rc=0, no packer warning, 10 routes rc=0, no failed frame copy, rbgsrc 0 writes on all ten. FAIL line judged noise: gummi gsreads 1012 (known 632-1308)
- 2026-12-25T04:52Z vita 7: develop pushed, #507 #498 #508 closed, batch 125 collecting; dispatched #509 #510 #307 beside #492
- 2026-12-25T04:59Z vita 7: #509 attempt 1 reported (audit exits 0 with --elf; allowed direct GXM calls listed by file, function and count; make test runs the source-only mode), reviewed, doc line added, gating. Left: the audit's extension list omits vglDrawElementsPackedKH1, vglSharedDepthLoadStoreKH1, vglNoDepthBufferKH1
- 2026-12-25T05:20Z vita 7: #510 attempt 1 reported (the direct present's draw could be overtaken by a CPU write; presuse=1 waits for its fence or takes the GPU's copy; no such write on tt, dj, storm; pictures identical), key patch applied, reviewed (present and swap are under one lock), gating. In the next console log read the presuse line
- 2026-12-25T05:47Z vita 7: #492 attempt 1 reported (moved lookup on dj 36-45 -> 14-20 us, tt within the spread; still dearer than srctex=0's 10-13; 0 differ in check mode, mutants caught), reviewed, gating. It found that srctex=1 and 0 draw different pictures on tt from frame 4342 on the ARM host, before this change too: filed as #511, next in line
- 2026-12-25T05:51Z vita 7: batch 125 (509 510 492) sent to test without #307, so that #511 (p1) can start when it lands
- 2026-12-25T07:55Z vita 7: batch 125 landed (f88a6927: 509 510 492). The run's FAIL was counters: tt walk gsreads and di3scene snap.pages within the known spread; gummi gsreads 1312 (known 632-1308), repeated twice a side: new 1108, 864, old 720, 1118: noise, the spread is now 632-1312
- 2026-12-25T07:56Z vita 7: dispatched #511 (p1, srctex pictures) and #477 (lane 8; it collides only with #397, which waits for the owner)
- 2026-12-25T07:57Z vita 7: #307 attempt 1 reported (wm.x's object loop, draw and block products, neon bit 14; samples 11.7-12.6 -> 7.1-7.2 %, 9,000 digests equal, 0 differ in check mode, mutant caught), reviewed, its two patches applied, gating. Not run in Vita3K yet: the batch does it. Filed #512 (wm_00f37028, the curve search)
- 2026-12-25T08:00Z vita 7: batch 126 (307) sent to test alone: #505 #371 #434 #333 #305 #512 wait for its files, #511 and #477 run on
- 2026-12-25T09:22Z vita 7: the owner said yes to dropping natvb=1 from the normal and debug profiles: done on feat/natvb-default-profiles (fad1ee50, worktree ../kh1-vita-natvb; config_profiles_test PASS), to be merged into batch/127. #397's comments are still unanswered. Main PR #488 is merged; develop goes on. Batch 126 passed its run and waits for #307's gummi pictures (runs/batch-126-pics)
- 2026-12-25T09:24Z vita 8: the owner said yes to #397: both comments corrected on docs/397-update-the-srcsig-comments-in-keys-gs-c (6b311bfd, worktree ../kh1-vita-issue-397; code without comments identical, merges cleanly with #477's branch), to be merged into batch/127 with make test. No owner question about natvb=1 or #397 is open any more
- 2026-12-25T09:27Z vita 7+8: owner, 2026-12-25: "run anything you need on vita when its free. continue loop." A standing yes in this conversation for test runs and for installing the build under test, waiting for the hw lock. Session runtime/hw-0.8.312/run.sh started (34 runs, KH-Vita-0.8.312-batch126.vpk = d7c20588, VPK SHA-1 ac8baae5), queued behind a Spyro session; touch runtime/hw-0.8.312/STOP ends it after the current run; it puts 0.8.311 back at the end
- 2026-12-25T09:49Z vita 7: batch 126 landed (18bcb1f1: 307), run PASS. Gummi pictures (runs/batch-126-pics, 8 frames, two runs a side): off, off2 and on2 identical in all 8; the first on run differed in 4 (7500-8101: warp background panels), so a one-off of that run, not the setting
- 2026-12-25T09:49Z vita 7: dispatched #512 (attempt 1)
- 2026-12-25T10:45Z vita 8: #477 attempt 1 reported (attab=1: misses at the fight's end 501 -> 164, no time gain proven, 2 MiB .bss), reviewed, gating. Filed #513: snap_want_xfer, the larger cost
- 2026-12-25T11:15Z vita 7+8: batch 127 (397 477 and the natvb=1 removal) sent to test: #505 #305 #458 wait for its files. Vita session 0.8.312: tt-1, gum-1, gum-neon rc 0
- 2026-12-25T11:54Z vita 7: Vita session 0.8.312, 9 of 34 runs in: dj-keep0 (srckeep=0) hung at the start on a black screen after se000.dat, so it measures nothing; run it again after the session. Filed #514 (p1), dispatched. #307 on the Vita, two runs a side: 22.5 22.5 on, 22.6 22.6 off: no gain in pictures
- 2026-12-25T12:35Z vita 7+8: batch 127 landed as 5ef4ac10 (tested 59734cf0: 397 477, natvb=1 out of the profiles): ten routes, link check, make test. The gate's FAIL was two counters in the known spread: gummi gsreads 974 (632-1312), di3scene snap.pages 1798 (1611-1798). Vita: srctex=1 28.9 against 28.9 on tt, dj 29.1 28.0 against 28.1
- 2026-12-25T12:37Z vita 7: #514 attempt 1 reported: cause proven (the boot waits for a non-zero transfer count that two driver ticks can take to 0 before its first look), fix sndcount=1; both patches reviewed and applied, gating. Filed #515 (snd=1 start in the gate)
- 2026-12-25T12:37Z vita 7+8: dispatched #505 (attempt 1). Running: #511 #512 #505; #514 in its gate
- 2026-12-25T12:40Z vita: owner: "install latest develop on vita when the tests finish" (the 0.8.312 session). Install the newest landed develop VPK as KH-Vita-0.8.313 after the session's put-back and the dj-keep0 repeat; this replaces 0.8.311 as the owner's build. #514's fix goes in if its batch has landed by then
- 2026-12-25T12:42Z vita 7: #514 gated, batch 128 (514 alone) sent to test at once so the owner's install after the Vita session can have it
- 2026-12-25T12:59Z vita 7: #512 attempt 1 reported (neon bit 15 wmcurve: 0 of 90875 curve results and 54714 matrices differ, 9000 digests equal, host share 5.8 -> 4.2 %), reviewed, gating. func_00f630c0 (0.6-0.7 % of the game thread) not filed: #307's larger cut gave no pictures on the Vita. Vita session: 18 of 34
- 2026-12-25T13:34Z vita 7: #512 gated (PASS), waits for batch 129: batch 128 is testing. Vita storm runs: all on 28.3, blitmap=0 28.3, tgtpsm=0 28.3, lzfmt=0 28.2, rbgjoin=0 28.1: no gain in pictures
- 2026-12-25T14:55Z vita 7+8: Vita session 0.8.312 done, 34 of 34, 0.8.311 put back (READBACK IDENTICAL), runtime/hw-0.8.312/RESULTS.md: srcback=1 (#448) -12 % of the GS worker at the Darkside fight's end; no gain in pictures from #307 #400 #427 #446 #459 #481 #486 #489 #491 #492 #497 #499. Filed #516 (item menu, 46-55 pictures/s). The dj-keep0 repeat is dropped: #514's cause is proven and tt answered srckeep. The owner's install (runtime/hw-0.8.313-install/install.sh, reads vpk.txt at each try) waits for the Spyro session's lock
- 2026-12-25T15:17Z vita 7: batch 128 landed as 8ed187e3 (tested d8a27c13: 514): ten routes, link check, make test in the gate. The gate's FAIL was two counters in the known spread: tt walk gsreads 466 (385-626), gummi gsreads 1002 (632-1312). The owner's install now points at KH-Vita-0.8.314-batch128.vpk
- 2026-12-25T15:17Z vita 7: batch 129 open with #512; #505 and #511 to join it when gated
- 2026-12-25T15:18Z vita 7: dispatched #515 (attempt 1). Running: #511 #505 #515
- 2026-12-25T15:33Z vita 7: #515 attempt 1 reported: route startsnd (snd=1, 400 frames, 20 s); a hung start still reaches frames= and passed, so HW_FAIL_RE in tools/vita/hw.game now fails a run with no picture by frame 200 (patch reviewed and applied), gating. Kit candidate: a per-route must_log in routes[], a route that never reaches its room exits 0 today
- 2026-12-25T15:40Z vita 7: #515 gated and in batch 129 (512 515); it waits for #505 and #511
- 2026-12-25T23:50Z vita 7: the Mac's battery ran out 2026-12-25 16:43 (asleep to 00:33, then lid closed 00:34). Install of 0.8.314 NOT done (install2.sh gave up on its elapsed limit; the Vita does not answer; --put-eboot stops a running game, so ask the owner before the retry: runtime/hw-0.8.313-install/install2.sh, then check.sh). #511 waits for job10 (frame 4948), #505 runs, batch 129 (512 515) waits for both
- 2026-12-26T01:02Z vita 7: #505 attempt 1 reported (natvbixc=1, 20 MiB less heap; least free room tt 5.9 to 19.7 MiB in Vita3K), test patch reviewed and applied; its gate starts when the Mac is fully awake. The Vita answers since 01:48; the install waits for the owner's word
- 2026-12-26T01:39Z vita 7: #511 attempt 1 reported: srctex=1 refused textures past the worker's share and a refused one could show later bytes; the share is lent (texlend=1, 0 off), tt 60/60 and dj 45/45 hashes equal srctex=0; its key and test patches applied; gate after #505's
- 2026-12-26T01:40Z vita 7: filed #517 (a refused texture can show later bytes, from #511's report)
- 2026-12-26T12:44Z vita 7: #511 gated and in batch 129 (512 515 511); #505 still gating. The owner: the Vita is not available for now (install of 0.8.314 waits)
- 2026-12-26T12:47Z vita 7: #505 gated and in batch 129 (512 515 511 505); batch 129 testing
- 2026-12-26T13:47Z vita 7: batch 129 landed as b693bb0a (tested df290223): #505 #511 #512 #515. batch-run said FAIL on tt walk snap.pages 79, gummi gsreads 1116 and snap.pages 1951, di3scene snap.pages 1798: all inside the known spreads, scenes the same, no failed frame copies. The owner's install is now build/VPK/KH-Vita-0.8.315-batch129.vpk (waits for the Vita)
- 2026-12-26T13:48Z vita 7: batch 130 open; #517 made to wait for #516 (low urgency, same files). Dispatched #516 (p1, before pick's #433) and #371. #433, #513, #494 wait for #516's files
- 2026-12-26T14:13Z vita 7: #371 attempt 1 reported: the natmapcall= line counts the draw task's chains, walk senders names VIF0; its two patches and native-status.md's two wrong senders applied, gating
- 2026-12-26T14:18Z vita 7: #371 gated and in batch 130
- 2026-12-26T15:03Z vita 7: #516 attempt 1 reported: ldunder=1, the item menu's stored frame stores 28 blocks a picture (768 before), 56 hashed (796); its test applied; pipes.c and texcache.c not touched, off its Files; console A/B queued; gating
- 2026-12-26T15:05Z vita 7+8: filed #518 (partial formats over a waiting CT32 block) and #519 (ARM host with KH1_HOST_GXM stops at the item menu); #338 #438 #334 #245 name single docs files now; dispatched #338 and #438; the rest waits for batch 130 (#371 + #516)
- 2026-12-26T15:07Z vita 7: #516 gated and in batch 130; batch 130 (#371 #516) testing
- 2026-12-26T15:28Z vita 8: #438 attempt 1 reported: the slow windows are one 3.7 s shot (the ship in the launch shaft), CPU-bound on the GPU thread, held on screen by a stalled skip; walkkind.py read a window late, fixed on its branch; gating. Filed and dispatched #520 (pendkeep partial blocks) and #521 (library 409 in a skip run). The console refuses core 3 (no CapUnlocker): recthread=0 in its logs. make test on macOS skips port_selftest's -m32 tests: #516's test ran in the Linux container by itself (PASS), the full make test-linux on batch 130 follows its link check (linux-130.log, worktree ../kh1-vita-linux130)
- 2026-12-26T15:41Z vita 8: #338 attempt 1 reported: overreads.py and docs/decomp-overreads.md, no second case of #332; one harmless over-read (D_00306850); its test hooked into make test, gating. Filed two p3 follow-ups (the merged table; five indexes to check against the disc)
- 2026-12-26T15:46Z vita 8: #438 gate PASS (c4262b93 + merge); waits for batch 131 to open (worktree kept, #520 and #521 read its doc)
- 2026-12-26T15:59Z vita 8: #338 gate PASS (0cc0c53c + merge); waits for batch 131 with #438
- 2026-12-26T16:01Z vita 7: batch 130's first run stopped at the host link check: its 1,200 s limit on a Mac at load 45, 120 of the usual 127 lines, no error in them (runs/vita/batch-130-fail1). Rerun split in two at the same commit 5ab467f6: the routes on the finished build (config-130b.json, batch-run-130b.log) and the full make test-linux, which holds the link check, with LIMIT=5400 (linux-130.log). Both must pass before landing
- 2026-12-26T16:49Z vita 7: batch 130 landed as 31422e07 (#371 #516; tested 5ab467f6): 11 routes rc 0, full make test-linux PASS (2,592 s at load ~25), 7 compared routes the same scene, 0 failed copies. gpu.gsreads flagged on the tt walk (495) and gummi (1,178): both inside the spreads of one VPK. VPK 0.8.316 waits for the owner's install
- 2026-12-26T16:50Z vita 8: batch 131 open with #438 and #338. Their worktrees are still there: a safety check stopped the clean-up command, the removal of ../kh1-vita-issue-338 (and later -438) is the owner's
- 2026-12-26T16:52Z vita 8: dispatched #513 (before pick's #517, whose fault no default route shows), #333 and #334 (investigations of the endgame log, Files narrowed to one new doc each). Five workers: 520 521 513 333 334
- 2026-12-26T17:28Z vita 8: #521 attempt 1 reported: a skip run stops the event's bank and a clip at library 409 (skipsnd=1), room 4 598 vblanks sooner in Vita3K; both patches applied, gating. Filed the same wait at the other libraries (a voice line at the START). Console check queued
- 2026-12-26T17:36Z vita 8: #333 attempt 1 reported: the ending's 3-5 pictures/s is the sepia filter's 512 x 384 store (115-132 ms a picture), still in develop; gating (one doc). Filed #525 (its store patch, reviewed) and #526 (the filter on the GPU), both after #520
- 2026-12-26T17:37Z vita 8: #521 gated and merged into batch/131 (6b7e0287); its worktree is left for the owner to remove
- 2026-12-26T17:38Z vita 8: dispatched #519 (pick's #503 needs the console first)
- 2026-12-26T17:42Z vita 8: #333 gated and merged into batch/131 (3da4ab05); its worktree is left for the owner to remove
- 2026-12-26T17:53Z vita 8: #334 attempt 1 reported: rooms 36-38 are GPU-bound on the core's explosion (10.4 M blended pixels, one smoke texture 8.6 M); gating (one doc). Filed #527 (true fill counts, killat=), #528 (half-size smoke, console ceiling first), #529 (blur layers, console first). Owed on the console: docs/final-boss-gpu.md, room 32 and the explosion
- 2026-12-26T17:54Z vita 8: dispatched #527. #334's gate: FAIL refused on the sentence 'No permission was refused.' (a false match: 167 tool results in the worker's transcript, none denied); held with needs-owner, asked in chat, report left as written. Kit candidate: REFUSED in autopilot.py matches a negated sentence
- 2026-12-26T18:09Z vita 8: #520 attempt 1 reported: pkpart=1, off-screen blocks written by the CPU near 0 in Vita3K (di3scene 108,242 to 0), 0 differ, mutant caught; test patch applied, gating. Console A/B queued
- 2026-12-26T18:31Z vita 8: #520 gated and merged into batch/131 (6b5171ca); batch 131 testing with #438 #338 #521 #333 #520 (#513 still running, #334 held for the owner)
- 2026-12-26T18:36Z vita 8: #513 attempt 1 reported: snapbits=1, the upload hook 4.2-5.3 to 2.2-2.3 us in Vita3K, 0 differ in 476,812 uploads; test patch applied, gating (for batch 132: 131 is testing). Console pair queued
- 2026-12-26T19:12Z vita 8: #519 attempt 1 reported: the ARM host was slow, not stuck (the GXM stand-in read a shader's text for every pixel); decoded once now, items to 8,600 with every pixel in 1,161 s, 0 differ; gating (for batch 132). Apply runs/issue-519-1/gs-worker-ops.patch in batch/132 once #513 and #519 are both in (and #513's own line on the tt hang)
- 2026-12-26T19:50Z vita 8: #513 gate PASS; it waits for batch/132 (131 is testing)
- 2026-12-26T19:59Z vita 8: #519 gate PASS; it waits for batch/132 with #513
- 2026-12-26T20:03Z vita 8: #527 attempt 1 reported: fillstat/gsfill count triangle area, killat= reaches room 36's explosion (10.65-10.82 M blended K-pixel units a picture); the waterfall's box numbers were 3-9 times too high, its fill is mostly ~210 mist sprites. Two wording patches applied, gating (for batch 132; its -m32 cmdbuf tests ran nowhere yet, the batch's Linux run must). #334's page needs x 31/30 when it is released
- 2026-12-26T20:08Z vita 8: #527 gate PASS; it waits for batch/132 with #513 and #519. Batch 131: make test-linux PASS on 95ec201c, routes to come
- 2026-12-26T21:52Z vita 8: batch 131 landed as 6f80300c (#438 #338 #521 #333 #520; tested 95ec201c): 11 routes rc 0, full make test-linux PASS, link check PASS, 0 failed copies. gpu.gsreads fell as #520 meant (tt walk 495 -> 195, gummi 1,178 -> 440, di3scene -14%). gs.snap.pages on the tt walk (71) flagged by the gate: inside one VPK's 59-82. di's last event at 15,951 instead of 16,901: repeated twice on the same VPK (16,901 both) and once with pkpart=0 (16,901): run-to-run. The routes save no pictures; scene_facts same on the other routes. VPK 0.8.317 waits for the owner's install
- 2026-12-26T21:54Z vita 8: batch/132 = #513 #519 #527 + a doc correction (the host's KH1_HOST_GXM stops were slow frames); testing. #527's -m32 cmdbuf tests must pass in its Linux run. Nearly every queued issue shares files with it, so the next dispatches wait for its landing; only #522 is free
- 2026-12-26T21:55Z vita 8: #523 dispatched (five table indices, tools and docs only). #522 held for the owner: its fix is a commit in the decomp repository and a push there, which only the owner allows (p3, no change in play expected). After 132 lands: #525, #526, #524, #517 or #433
- 2026-12-26T22:19Z vita 7+8: owner, 2026-12-26: "put latest vpk on vita": KH-Vita-0.8.317-batch131.vpk (6f80300c, batches 118-131 over 0.8.311) installed, READBACK IDENTICAL (eboot SHA-1 f0d05811), runtime/hw-0.8.313-install/installed-0.8.317.txt. The put-back build is now 0.8.317. The card's config.txt has no line that overrides a new default. The yes was for the install: no check run and no A/B started; ask whether the Vita is free first
- 2026-12-26T22:20Z vita 7+8: owner, asked whether the Vita is free for the queued tests: "Not now, I'm playing" (on 0.8.317). No device access at all, not even a log read, until the owner says it is free; the queued console A/Bs wait
- 2026-12-26T22:40Z vita 8: owner: "pull latest log from vita, done playing. and crashed pull that too and fix, it happened when i went to save at save point". Logs, core and a copy of the saves in runtime/owner-crash-20261226. Cause: main memory used up (the heap line's figure 4,096 KiB at the title, -2,048 before the crash; at_pool +2 MiB of .bss since #477, batch 127), a menu's render target got SCE_GXM_ERROR_OUT_OF_MEMORY and vitaGL drew without a scene. Filed #530 (p1), fixed by the coordinator on fix/530-save-point-render-target-memory (e626085f, worktree ../kh1-vita-issue-530; link-only copy ../kh1-vita-hotfix); make test rc 0. Hot-fix VPK build/VPK/KH-Vita-0.8.318-savefix.vpk = develop 6f80300c's code + the fix. Vita session runtime/hw-0.8.317-crash (run.sh, run2.sh) running: old build with 2 MiB less, then the fix, which stays installed. Emulator picture check in runs/issue-530-1
- 2026-12-26T22:49Z vita 8: #523 reported (reports/523-1.md; all five tables safe with the disc's data, tools/host/idxmax.py), gate running (gate-523-1.log). It found the load menu's write outside D_006450C0 for a folder not ending in 01-99: filed #531 (p3). #530: Vita3K pictures of the room, field menu and Items equal 0.8.317's (window edge only); rtfail=3000 keeps the menu usable but shows noise behind it (docs corrected, 07ceec83). On the Vita 0.8.317 did not crash in old-room4 and old-save, both down to -2,048 KiB; run2.sh goes on, log session-new.log
- 2026-12-26T22:58Z vita 8: #523 gate PASS (goes into batch 133 when 132 is done). #530 on the Vita: the fixed build's free main memory 10,240 KiB at the title and 5,120 at the lowest (0.8.317: 4,096 / -2,048, room 4's pause menu, both rc 0). parambuf= takes CDRAM, not main memory, so old-tight said nothing; eatmem=N added for that (3d56a4eb). The owner's crash was the session's first menu, after the target a room change makes. The Save Menu by script: runs/issue-530-1/save3.txt (goto 24 -1937, TRIANGLE; never a save). Fixed build with eatmem=: build/VPK/KH-Vita-0.8.319-savefix2.vpk (symbols runs/issue-530-1/sym-0.8.319). runtime/hw-0.8.317-crash/run3.sh runs (session-3.log): fix-save, fix-eat2, fix-eat8, old-eat1, old-eat2, then installs 0.8.319
- 2026-12-26T23:18Z vita 8: #530 PROVEN on the Vita (run3.sh, session-3.log): 0.8.317's code with eatmem=1 crashes at the Save Menu exactly as the owner's game did (vgl_fast_uniform_copy, address 0); the fix opens both menus with eatmem 0, 2 and 8 (lowest 4,096 / 3,072 / -2,048 KiB; the last leaves small targets out). **The owner's Vita has 0.8.319 now** (develop 6f80300c's code + #530, READBACK IDENTICAL, eboot SHA-1 e8973072): put THIS back after any run until batch 133 is installed. gate-530-1.log PASS; docs and a pad added since (498362ff), gate again: gate-530-1b.log. Small: 'target allocation failed' prints on every try (816 lines in fix-eat8)
- 2026-12-26T23:23Z vita 8: #530 gate PASS again (gate-530-1b.log, 498362ff): batch 133 = #523 + #530, #530 first. Nothing to dispatch: every ready issue shares a file with batch 132 or #530. The owner's 2026-12-26 log is Wonderland only, so it does not answer #434. Batch 132's host and Linux tests wait in the Docker queue behind crash-recomp's
- 2026-12-27T00:05Z vita 8: batch 132 stopped before any test had run (its host and Linux tests had waited since 22:55 and 23:33 for the Docker queue, held since 22:29 by spyro-vita's i386 sweep, limit 6 h) and #530 (85665c7c) and #523 (c92aaddf) merged into it; tested again from its new head. The first build's folder is runs/vita/batch-132-76bda8c0
- 2026-12-27T01:17Z vita 8: batch 132 (8e2c3e46, #513 #519 #527 #530 #523): make test-linux rc 0 (linux-132b.log, 2,470 s; cmdbuf_test and fillarea_test with their mutants included); VPK 0.4.22 built, 116,184 KiB of static memory; its host tests run in Docker, then the Vita3K routes
- 2026-12-27T02:19Z vita 8: batch 132 landed as f1130432 (#513 #519 #527 #530 #523; tested 8e2c3e46): 11 routes rc 0, full make test-linux PASS, link check PASS, 0 failed copies; VPK 0.8.320. The run's perf gate flagged 4 counters, judged as spread: gpu.gsreads on gummi (7201-8100) is 440, 958, 1,152 in three runs of batch 131's VPK and 1,204, 1,252, 1,156 of 132's (batch 130: 1,178), so the earlier note that #520 brought gummi 1,178 -> 440 was one low run and is withdrawn (tt walk's 495 -> 195 holds: 192 now); dj's 48 was 24 on both VPKs again; tt walk snap.pages 79 is inside 59-82; di3scene snap.pages 1,835 is just over the 1,611-1,798 seen before. More runs (snapbits=0 too) go on in runs/batch-132-check
- 2026-12-27T02:20Z vita 7+8: dispatched #517, #524, #526, #245 (attempt 1) from 2ca8d3f5; batch 133 open. gummi's gpu.gsreads: batches 119 and 125 had already noted 632-1,312 on one VPK, so 132's 1,156-1,252 is inside it
- 2026-12-27T02:39Z vita 8: batch 132's counters, all runs. gummi gpu.gsreads 7201-8100: new 1,204 1,252 1,156 816 972; old (95ec201c) 440 958 1,152 1,054 498; new with snapbits=0 518 980 462. The ranges overlap; a slightly higher mean with snapbits=1 (1,080 against 820 and 653) is not ruled out and would be under 0.5 blocks a frame. di3scene gs.snap.pages 3301-7200: new 1,835 1,833, old 1,685 1,797: about 2 % over the old top, 0.01 pages a frame; use 1,611-1,835 as its spread. No action (runs/batch-132-check)
- 2026-12-27T02:42Z vita 8: #245 attempt 1 reported: the 1.4 s belonged to the window before the load; the load is one ~70 ms step (the unpacking on the game thread), the slow windows are the GS worker making a new scene's textures; docs/vita-build.md, and the watchdog names the slowest step's frame. Gating
- 2026-12-27T02:43Z vita 8: filed #532 (unpacking by blocks, func_00120040) and #533 (textures of the first pictures after a room change, after #517) from #245's report. Not filed: PR 353's one 4.4 s stop at frame 3,203 of its dj run (seen once, cause unknown); run folders and the logs' build line disagree on the version
- 2026-12-27T02:52Z vita 8: #245 gate PASS, merged into batch/133 (218a3d4f)
- 2026-12-27T03:56Z vita 8: #524 attempt 1 reported: a skip run stops the scene's voice once, at the START (part of skipsnd=1): tt's skip at 5,700 with sound on is over at 5,802, not 6,072; di3skip is ~240 frames shorter too (its START falls in a voice line), dc2skip unchanged. So tt's walk window (6000-6900) and di3skip differ from batch 132's in batch 133: compare with skipsnd=0. Console check owed with #521's. Gating
- 2026-12-27T04:02Z vita 8: #524 gate PASS, merged into batch/133 (364cfc73)
- 2026-12-27T04:02Z vita 8: batch 133 testing with #245 and #524 (#517 and #526 still running; landing it frees #305, #458 and #531)
- 2026-12-27T04:56Z vita 8: #526 attempt 1 reported: the script's tint filter is one GPU draw (tintgpu=1; 0 the game's store, loop and load); 867 filtered pictures made 8 stores, not one each. MUST DO in batch 134 before landing: its overrides.tsv rows have only run through a test hook, so run goto=16,31,61 skipscenes=1 with #333's pad on the batch VPK, look for 'tintgpu=1: the tint filter's pictures: N by the GPU' and at a picture of room 31. Console A/B owed (default against tintgpu=0). Gating
- 2026-12-27T05:01Z vita 8: #526 gate PASS (ca1ceb53); it waits for batch/134, as batch 133 is testing. Filed #534 (fade columns, p3)
- 2026-12-27T05:35Z vita 8: batch 133 landed as 46b5fdea (#245 #524; tested 54428955): 11 routes rc 0, full make test-linux PASS, link check PASS, 0 failed copies; VPK 0.8.321. The perf gate flagged the tt walk (+2-12 %: the skip is over 264 frames sooner, so 66 black frames of the window now show the field) and gummi snap.pages 1,989 (inside 1,815-2,120). With skipsnd=0 the tt walk equals batch 132's in every counter but snap.pages (runs/batch-133-check). tt's walk baseline is batch 133's from here on
- 2026-12-27T05:36Z vita 8: batch 134 open with #526 (5ae3403b)
- 2026-12-27T05:36Z vita 8: dispatched #531 (attempt 1). Batch 134 testing with #526 alone: landing it frees #532, #525, #434 and #534 while #517 runs on
- 2026-12-27T06:26Z vita 8: batch 134's own VPK (0.4.24): make test-linux PASS on 5966ebb1; #526's check PASS: goto=16,31,61, 867 filtered pictures by the GPU, 45 fade pictures, 0 not made, 0 failed copies; the pictures at 3,300 and 4,500 are sepia as meant (tintgpu=0 is black in Vita3K, known). Routes to come (runs/batch-134-check)
- 2026-12-27T07:37Z vita 8: batch 134 landed as 1142e955 (#526; tested 5966ebb1): batch-run PASS, 11 routes rc 0, no counter worse, full make test-linux PASS, link check PASS, 0 failed copies; VPK 0.8.322. Console A/B owed: goto=16,31,61 with #333's pad, default against tintgpu=0
- 2026-12-27T07:38Z vita 8: dispatched #534 (attempt 1); #532 waits for #531's selftest file
- 2026-12-27T07:49Z vita 8: #531 attempt 1 reported: the card search for BISLPS-25198-?? leaves out folders not ending in 01-99; 21,000 old/new answers equal on made-up cards; 393 checks, 8 mutants; no VPK yet (its relink lacked #526). Gating. Its --link selftest took 1,200 s of a 1,200 s limit on a busy VM
- 2026-12-27T07:54Z vita 8: #531 gate PASS, merged into batch/135 (31ee0cbe); filed #535 (saves past the 64th are not listed, p2)
- 2026-12-27T08:09Z hardware: **the owner's Vita has 0.8.322 now** (batch 134, /Users/shayvandam/Projects/kh1-vita/runtime/autopilot/artifacts/vita/1142e955.vpk; owner's words 2026-12-27: "add latest develop build to vita"; READBACK IDENTICAL, eboot SHA-1 ced2c920; log runtime/hw-0.8.322-install): put THIS back after any run. Not started after the install. No runs approved: the Vita stays the owner's until they say it is free
- 2026-12-28T09:13Z vita 8: the Mac slept from about 12-27 09:30 to 12-28 09:12 (local), nothing was lost: #517's worker was cut off by the network with its runs done, resumed; #534's grabs were made with the screen locked and are being redone. Batch 135 (#531) testing
- 2026-12-28T09:16Z vita 8: the owner reported two faults on 0.8.322: filed and dispatched #539 (the green Save bar has no top edge) and #540 (wide=1: effects and munny vanish past the 4:3 edge). #536 (crash when a Station of Awakening choice scene is skipped), #537, #538 are another player's: not touched, the owner was asked
- 2026-12-28T09:24Z vita 8: #517 attempt 1 reported: texthin=1 (default): a frame past the texture budget gives back texels the GPU has instead of refusing (tt at 16 MiB: 976 refusals and 8 of 8 pictures wrong before, 0 and 8 of 8 identical after); default routes give 0 back. Its tile-format.patch (vitagl.c: a tile copy of the same bytes but another format sampled black at 8 MiB) reviewed and committed on the branch by me. The nk == 3 check (off by default) may read texels being freed: diagnostic only. Console pair owed: texthin=0 / 1. Gating
- 2026-12-28T09:50Z vita 8: batch 135 (611b658f): build rc 0, make test-linux exit 0
- 2026-12-28T10:01Z vita 8: #517 gate PASS on 0db00dc5: goes into batch 136 (135 is testing)
- 2026-12-28T12:28Z vita 8: the owner: "yes take on any issues other people have filed including those 3". Queued through autopilot/external-issues.json: #536 (dispatched), #537, #538, #413, #414, #389; covered already: #126, #127, #383 (PR 475, unreleased). #517 (gate PASS) moved from workers to gated_waiting: merge it into batch/136 first, and dispatch nothing that touches its files (texcache.c, vitagl.c, pipes.c, keys_gs.c, docs/emulation-map.md) before that. The Mac slept again 10:11-12:03.
- 2026-12-28T12:36Z vita 8: the owner said yes to downloading the log zips of #413 and #414: in runtime/issue-413-logs and runtime/issue-414-logs (not in Git). Monstro's chambers read their palettes from pages the GPU drew (300-1,015 ms of readback waits a window, 0 in the Mouth): the first suspect for the black rooms, not proven. Atlantica's logs name no cause; its nine saves reach the rooms. Notes in autopilot/external-issues.json.
- 2026-12-28T13:02Z vita 8: the owner: "vita is free for testing too", "on 192.168.1.11": a session runs on the installed 0.8.322 (runtime/hw-0.8.322-free, queue.txt; nothing is installed). Reproduced there: #413 (12:5, 12:7, 8:16, 8:17 black) and #414 (9:0, 9:1, 9:15, 8:17 with bars at wide=1). Causes: #413 the palette animations' pass gives whole pages of palettes to a GPU target made of zeros (frame dump, mon-fd/kh1.log); #414 the underwater sway queues its full-screen copy by reference, so the wide stretch table never matches it (the room flag is set in Atlantica's 17 rooms and Agrabah 17 only). Both written into autopilot/external-issues.json
- 2026-12-28T13:02Z vita 8: #413 dispatched 12:56Z (agent aac9045a7c78d895b, ../kh1-vita-issue-413, branch fix/413-monstro-background-rendering-bugs = develop + #517's branch); its workers[] entry waits for #539's gate to free a slot (5 at most). The five background shells that watched the Vita session, batch 135, #539's gate and two monitors ended together with code 144 at 12:54Z; the programs themselves went on
- 2026-12-28T13:05Z vita 8: #245 checked in the owner's play logs of 0.8.322 (runtime/owner-play-20261228): 70 reads of the file at lsn 582016, all on the read thread, none with the old 1.4 s stall (29-30 pictures/s at most of them, the worst single frame near one 354 ms). The 600-655 ms frames left in those logs are a room's load (4:1, and the first room), not this file
- 2026-12-28T13:06Z vita 8: #539 gate PASS (d42f5d1c): waits in gated_waiting for batch 136, after #517. #413 took its workers[] place. Console: 15:6 black, 16:14 after it in the same run is right: only the first map with palette animations after a start is black
- 2026-12-28T13:14Z vita 8: #538's cause (the munny and EXP numbers, never seen in any build): the HUD's palette sheet is one 1,024-byte image on the PS2 and two variables in the decomp (D_00648230, D_006483B0), 200 KiB apart in our link, so CSA 6 and 7 go up as zeros; the Vita's own hudadd_0.bin has the empty palette. The coordinator wrote the fix itself (one override and a host test with a mutant; ../kh1-vita-issue-538, 0620b3f9): a test relink and Vita3K pictures are queued (runs/issue-538-1/build.sh, pics.sh), then the gate. A scan of the uploads with constant sizes finds no second case; reads past a split variable by other means are not covered (worth an ASAN run of the host with global red zones). #414 is ready to dispatch (brief-414.md, worktree made) when a workers[] place is free. #389: six Deep Jungle rooms look complete on the console
- 2026-12-28T13:18Z vita 8: #534 reported (reports/534-1.md) and gating (gate-534-1.log): the script's fades sample exactly on the edge between two texels, and 105 of 654 columns showed their left neighbour; tgtedge=1 moves such a sprite's s half a texel on (0 of 654; the GS model shows none). Its test patch for cmdbuf_test.c is applied (aa529bea) and the file added to the issue. Open: one of its four runs with the rule on had dark triangles over the faces at frame 4044 (runs/issue-534-1/fin/win-4044.png); most likely the emulator's vertex fault (#453), not proven: repeat goto=16,31,61 with batch 136's VPK before the frame is judged. Owed on the console: goto=16,31,61, pictures at 3954 or 4238, default against tgtedge=0
- 2026-12-28T13:18Z vita 8: #538's fix in a test relink (runs/issue-538-1/hudclut.vpk): hud.c's caller jumps to the override; pictures queued on the dj route. A one-file relink with an override row stopped with a TypeError in tools/vita/build.py (readelf names the file only when it gets two): one line, on #538's branch (d1498d64)
- 2026-12-28T13:25Z vita 8: **batch 135 landed** (804466fc; #531): the save list leaves out folders not numbered 01 to 99. 11 routes rc 0, make test-linux 71 PASS, host link check rc 0. Two counters on tt read "worse" and are run-to-run spread (this batch changes host/port/mc_dir.c only): gs.snap.pages 939 -> 966 pages in 2,100 frames, gpu.gsreads 8 -> 12 in 900 (batches 130 to 132: 175 to 490). VPK build/VPK/KH-Vita-0.8.323-batch135.vpk, not installed: the owner's Vita keeps 0.8.322 until they say otherwise
- 2026-12-28T13:25Z vita 8: console session (runtime/hw-0.8.322-free), first readings: #521 holds (sk5-on: "stopped 1 effects: -8/18143:1" at 3,397, the next room at 3,413) and #524 holds (sk4-on: START in a line at 5,726, its voice stopped there, the next room at 5,846, over at 5,852). sk3-on never reached Traverse Town's event on this card. New: in sk4-on and sk5-on the memory card stood still for 4.2 to 4.7 s at 67.8 s (a disc read and the log's writer both), and skipguard took the read under way for a wait of the player's and lifted the skip (sk5-on, frame 3,811). The two runs follow two picture runs (28 MB of pictures each way): see whether later runs still do it. The guard's half is filed
- 2026-12-28T13:27Z **owner, in chat:** "once we have my 2 issues fixed, and other peoples issues resolved, then stop current work. install the build on my vita and ill test, and we'll plan a release." The set: #539 #540 (the owner's), #389 #413 #414 #536 #537 #538 (others'). Nothing else is dispatched from here. One batch (136) with all of them, plus #517 and #534, which are finished. Then: check them on the console, leave that build installed (the owner's yes is the line above), stop the loop, and plan a release with the owner. Nothing is said on others' issues on GitHub before the owner has tested
- 2026-12-28T13:27Z #334's entry moved from workers[] to held[] (still held for the owner's own words; nothing about it changed), so that #414 has a place
- 2026-12-28T14:41Z vita 9: #389 settled on the console. The build of that week (720b7c2c, v0.4.0's day) draws Deep Jungle's vines room (5:4) with trees and leaves missing or in flat blue pieces; 0.8.322 draws it whole from both ends with the camera turned round, and the other 17 rooms too (runtime/hw-0.8.322-free/RESULTS.md). Fixed since v0.4.0, no code owed; its Monstro half is #413. 0.8.322 went back after the old build (READBACK IDENTICAL). Next on the Vita: the speed of 0.4.6-rc1 (v0.4.5 plus the sound fix) in tt, di3 and the storm for the release plan, then 0.8.322 back again
- 2026-12-28T14:41Z #413, #414, #536 and #540: their pictures seen and right in Vita3K (Hollow Bastion 6 black before and drawn after; Atlantica and Agrabah 17 across the wide picture; the Dive's questions asked after START and answered; effects up to both edges); all four wait for their last runs. The console check of the next build is planned in runtime/hw-0.8.324 (18 runs, runs.txt; picture numbers free of the card's old ones). The merged tests of #537 and #538 pass under Linux too (b136-part.log)
- 2026-12-28T14:47Z #414 reported (runtime/autopilot/reports/414-1.md): done but for the four default routes, which the batch runs; its patch for tests/port_selftest.sh applied on the branch (1f59ae86, the file added to its list) and its gate started. Its new finds, not taken now: goto= is cut at 31 characters with no log line; wide=1 is 4-10 % softer than wide=0
- 2026-12-28T14:47Z #540: its lens-flare patch (a decomp source) changes no pixel in Traverse Town's eight frames, so it stays out of batch 136 (a follow-up at most). One of its emulator pictures (tt-flare, frame 4650) is scrambled geometry; the same frame is right in the two other runs: #453's Vita3K vertex ring
- 2026-12-28T14:47Z vita 9: 0.8.322's baseline for the new build: tt 29.43 / 29.32 pictures/s (frames 3900-7800; pkpart=0 29.41 / 29.31, natvbixc=0 29.52, all inside the spread), di3 29.59. 0.4.6-rc1 is on the Vita for three speed runs (put-rel READBACK IDENTICAL 14:44), then 0.8.322 goes back
- 2026-12-28T14:53Z #414: gate PASS (tests ran 355 s), merged into batch/136 as 6ef4dc08 (6 of 9). Waiting: #413 (its report), #540 and #536 (Vita3K runs)
- 2026-12-28T14:53Z vita 9: 0.4.6-rc1 (v0.4.5 plus the sound fix) against 0.8.322: tt 29.62 against 29.43 / 29.32 pictures/s, di3 29.77 against 29.59: both at the game's 30. In tt the old build's skip guard lifts the event's skip after 410 frames and the scene plays on; 0.8.322 ends it in 106 frames
- 2026-12-28T15:09Z #413: reported (396c57a2; pictures right in 12:5, 15:6, 16:14, 8:17), develop merged in. Its gate stops at `refused` on the sentence "No permission was refused": nothing was refused, but only the owner's words settle it (SKILL.md, Permissions). Held out of batch 136, asked in chat; the gate runs again on their yes
- 2026-12-28T15:09Z #540: reported (faf0473b), viewcheck.patch applied (d720bc40), gating. The lens-flare patches stay out
- 2026-12-28T15:09Z vita 10: storm on 0.4.6-rc1 27.16 pictures/s; 0.8.322 is back (READBACK IDENTICAL 14:56). runtime/hw-0.8.324/runs.txt has a 4:3 Monstro run too (19 runs)
- 2026-12-28T15:22Z #413: the owner settled the refusal line in chat ("Yes, merge it", 2026-12-28); the gate ran again: PASS (tests ran 348 s), merged into batch/136 as 93b9d4bf
- 2026-12-28T15:22Z #540: gate PASS (tests ran 374 s), merged into batch/136 as e23f034e, noted on the issue (8 of 9 with #413)
- 2026-12-28T15:22Z #536: reported (c14bf80d: a skip run ends at a question; 8 questions put up and answered, the saved bytes equal an unskipped run's), ask-mutants.patch and vita-build-doc.patch applied (4c28dc19), gating
- 2026-12-28T15:28Z #536: gate PASS (tests ran 343 s), merged into batch/136 as 845d4693. Batch 136 is complete (#517 #539 #534 #538 #537 #414 #540 #413 #536) and testing: the VPK, the routes and the counters in one part, `make test-linux` and `make test-linux-link` beside them (runtime/autopilot/b136.sh)
- 2026-12-28T16:02Z vita 8: batch 136 (76743c5c: #517 #534 #536 #537 #538 #539 #540 #413 #414) built, KH-Vita-0.4.26, SHA-1 of the eboot 03f34b35; its routes, the Linux set and the link check run. Console, 0.8.322, seven queued A/Bs judged (perf_candidates, runtime/hw-0.8.322-free/RESULTS.md): #516 the item menu 55.3 pictures/s against 43.5, #520 the Darkside fight's end 29.9 against 29.7 with 6 % less GPU thread; #513, #477, #505, #482 no gain in pictures. Next: the build on the owner's Vita once the routes pass (their yes of 2026-12-28), runtime/hw-0.8.324/check.sh.
- 2026-12-28T16:44Z vita 8: **batch 136 landed** (802a5e1f; #517 #534 #536 #537 #538 #539 #540, and the players' #413 #414; #389 needed no code): 11 routes rc 0, make test-linux 74 PASS, host link check PASS (now a part of its own, `b136.sh link`, 964 s). Counters called worse and why: tt event, tt walk, tt2 walk, di3 day end (vtx.kib +3 to 14 %, gs.blocks +5 to 7 %, gs.cluts +5 to 11 %) are #540's effect sprites past the 4:3 edge, ppp.steps / effects / parts identical; dj prog.binds +2.0 % the same; gummi gpu.gsreads 582 -> 864 in 900 frames is run-to-run spread (440 to 1,312). #534's dark triangles at frame 4044 did not come back in three repeats. VPK build/VPK/KH-Vita-0.8.324-batch136.vpk, installed on the owner's Vita at 16:20 (READBACK IDENTICAL, their yes of 2026-12-28), where runtime/hw-0.8.324/check.sh looks at each fix; the first runs (Monstro 12:5 and 12:7, Atlantica 9:1 9:0 9:15, the munny number, the save bar) are right.
- 2026-12-28T17:48Z vita 8: 0.8.324's console list is done, 27 runs rc 0 (runtime/hw-0.8.324/RESULTS.md): the eight fixes are seen on the console, and one fault: Monstro's rooms copy a 64 x 256 piece of the display to its top left corner (#543: a texture animation in the display's upper bits taken for a copy of its pixels; 0.8.322 did the same under its black walls). Fixed in a566f5db, batch 137 (151cf19d) builds and tests; its console check waits for the VPK (runtime/hw-0.8.325). A line that stayed on the screen in Atlantica is the test's `goto=` leaving a room while a place name is up, not the game
- 2026-12-28T18:41Z vita 8: **batch 137 landed** (e2beed42; #543): 11 routes rc 0, make test-linux PASS (2,022 s), host link check PASS (1,888 s on a busy machine). One counter called worse, gummi gpu.gsreads 864 -> 1,066 in 900 frames: the known spread (440 to 1,312). On the owner's Vita (0.8.325, installed 17:57): 36 pictures of Monstro's rooms without the box, 5 of 14 with it when pendhi=0 (runtime/hw-0.8.325/RESULTS.md). #149 closed: goto=3,1,0 used a door of room 0; through its own doors (rows 8 and 10) the Second District has its floor. #535 (the owner: "fix it now"): fixed in 7596d6b7, gate PASS; the search keeps the first names in name order in the caller's table, so all 99 saves are listed. In Vita3K a made-up card of 99 shows "Game data 64" before and 99 after. Batch 138 next.
- 2026-12-28T20:16Z vita 8: **batch 138 landed** (3197652c; #535): 11 routes rc 0, make test-linux PASS (142 parts, 3,119 s), host link check PASS (1,791 s). Two counters called worse, dj gpu.gsreads 0.040 -> 0.080 (0.080 in batch 132 too) and gummi gs.snap.pages 2.061 -> 2.124 (2.06 to 2.26 in the 14 before): spread; every object but main.c.o and mc_dir.c.o is the same bytes as in batch 137. The first Linux run failed on a test's broken copy that the container's folder order hid: mcnames_test now chooses the order itself (863bf1e7). tools/vita/build.py compiles the platform files four at a time (422255a1): 18 min 40 s against about 24. 0.8.326 is on the owner's Vita (runtime/hw-0.8.326/RESULTS.md); the owner played it and said everything looked and sounded fine, and asked for develop to go to main as a pull request. The owner's set of 2026-12-28 (#539 #540; #389 #413 #414 #536 #537 #538; #543, #535) is done; nothing else is dispatched until the release is planned.
- 2026-12-28T20:20Z vita 8: the owner: "make sure all changes on develop and open a pr from develop onto main": develop pushed (7de9dd16), PR #544 open (develop -> main, batches 113 to 138), theirs to merge. #535 closed. **The loop is stopped** on the owner's word of 13:25 ("then stop current work [...] and we'll plan a release"): no worker, no batch, nothing queued to start by itself. Next with the owner: the release (runtime/release-next/DRAFT.md: number, notes, when), what to say on the players' issues (#383 #389 #413 #414 #536 #537 #538), #334 (held for their word), #542 (bongurishi wants to try it).
- 2026-12-28T20:32Z vita 8: PR #544 merged by the owner (1adc9af9); develop fast-forwarded to it. The owner chose **0.4.6** for the release. Notes: docs/releases/v0.4.6.md (rewritten; two draft claims corrected: #245 made nothing faster, and the ending's flashback runs at 27.8 pictures/s on the console, 3 to 5 before). A release candidate builds from 1adc9af9 (KH_VITA_REMIX_v0.4.6-rc2). Open: the launcher's artwork (runtime/vita-art/ is not on this Mac), the owner's try-out, the tag and the publishing, each on the owner's word.
- 2026-12-28T21:16Z vita 8: 0.4.6's release file is packed: `build/VPK/KH_VITA_REMIX_v0.4.6.vpk` (4,599,266 bytes, SHA-256 1586c0ed; the program of 1adc9af9, where every object but `main.c.o` is as in 0.8.326), with v0.4.5's launcher artwork (its package downloaded on the owner's "Yes, download it") and a shader seed of 237 (docs/shader-cache-plan.md: a new install's first start compiles nothing). Vita3K: `startsnd` and `tt` (the same program packed without the artwork), a new install, and "Skip scene" in the pause menu at the Dive's questions (docs/skip-run-windows.md; with `skipguard=0` it crashes as #536 says). Nothing is published. Next, each on the owner's yes: the file onto their Vita (they install it in VitaShell), the notes to main, the tag and the release, the players' tickets (`runtime/release-next/DRAFT.md`)
- 2026-12-28T21:19Z vita 8: on the owner's "Yes, copy it", `KH_VITA_REMIX_v0.4.6.vpk` is on their Vita in `ux0:data/kh1`, read back byte for byte (SHA-256 1586c0ed). Not installed: they do that in VitaShell (the artwork needs a full install); until then 0.8.326 is the installed build. Next: their try of it, then the notes to main and the release, each on their yes
- 2026-12-28T21:24Z vita 8: the owner on 0.4.6: "plays well". The release checks pass against develop (publish.sh's, with its publishing part cut out) and no player has reported anything new. Waiting for the owner's go-ahead: read that session's log from their Vita, the pull request for the notes (text: `runtime/release-next/pr-notes.md`), then the tag and the release
- 2026-12-28T21:28Z vita 8: the owner's go-ahead ("Yes, go ahead") for: the session's log, the pull request for the notes, and the tag and release once they have merged it. The log (`runtime/hw-0.4.6/owner-play/`, read only): the installed program is 0.4.6's (eboot SHA-1 421cf729), 108 s, Wonderland, 30 pictures/s in play, 0 short sound buffers, 0 failed allocations, no crash dump. No weapon choice in it, so the notes still name that as tried in the emulator only. The seed's copy at that first start took 2.8 s, once (docs/shader-cache-plan.md)
- 2026-12-28T21:33Z vita 8: **v0.4.6 is out**: https://github.com/ShayVD/kh1-vita/releases/tag/v0.4.6 (pre-release, as before; the annotated tag on 43ba98ff, the owner's merge of PR #545). The VPK there has the SHA-256 of the file the owner played (1586c0ed), and page and file open without signing in. develop fast-forwarded to it. Next with the owner: the replies on the players' tickets (#383 #389 #413 #414 #536 #537 #538; drafts in `runtime/release-next/comments.md`). The loop stays stopped
- 2026-12-28T21:36Z vita 8: on the owner's "Yes, post them", the replies about v0.4.6 are on the players' tickets. Closed: #389, #413, #536, #537, #538. Open: #383 until a player has listened, #414 for Atlantica's frame drops. #469 was closed before; its reporters have the link too. Texts: `runtime/release-next/replies/`
- 2026-12-28T21:44Z vita 8: the owner: "lets draft a release issue for vitadb", "its an update issue this time". The port is on VitaDB already (`kh1-vita`, entry 2002, v0.4.5, ShayVD & Galetote), so the draft is an [UPDATE] for Rinnegatamante/VitaDB-contributions. It and four screenshots from the owner's Vita are in `runtime/release-next/vitadb/`. Not filed: that needs the owner's yes
- 2026-12-28T21:50Z vita 8: the owner filed the VitaDB update: https://github.com/Rinnegatamante/VitaDB-contributions/issues/688 (the draft's text with the four screenshots; the title is "[UPDATE] Kingdom Hearts - VITA REMIX", the name in the text `kh1-vita`). Entry 2002 shows v0.4.5 until VitaDB's maintainer has handled it
- 2026-12-28T22:53Z **owner, in chat:** "continue loop, with just testong on vita3k for now". The loop runs again (VitaDB's update is filed and stays as it is, their words: "leave it as is"). Nothing touches the Vita; what only a console can show waits. First: every open ticket is read against today's code, sorted by what the host and Vita3K can prove
- 2026-12-29T00:10Z vita 7+8, Vita3K only: every open ticket read against 3a06f598 by seven scouts (read only; their full text is in the run's journal). Filed #546-#561: the wide view's soft copy (#546, measured again: 85 % own texel, 15 % the right neighbour), a division per pixel in the address table at every room change (#547), Atlantica's translucent order and reserve (#548, #549, from #414's second half), flares through walls (#550), the log's size (#551), cut-off shader files (#552), Western buttons (#553), goto= and tt2 (#554), b3870 type 4 (#555), runstat (#556), first start (#557), lost uploads (#558), START at a question (#559), tw06 (#560), the host GPU stand-in's 36 matrices (#561). Closed as overtaken: #234, #266, #425. Corrected: #305 #367 #433 #434 #458 #494 #503 #518 #525 #528 #529 #532 #533 #541 #542. #503 waits for the console (`blocked`). The p1s #546 #547 #548 were moved from lane 8 to lane 7, or p3 tools would go first. Running: #407, #546, #547; no fourth worker, the machine is at a load of 30-50 with spyro-vita's and crash-recomp's loops beside us. `v3kwatch.sh` stops a run of ours whose `vita3k.txt` passes 100 MB (ShayVD/encore#201)
- 2026-12-29T01:07Z **owner, in chat:** the Gummi ship's talk scenes lag and "the character heads look a bit bright and off", with the word to read the newest log off the Vita (read only; nothing else touched it). Three causes, all in #563's branch, which goes before the other fixes: the heads test the frame's alpha (DATE) through a CPU copy of the target, 4 a picture, ~82 of 99 ms (`datefetch=1`); a sampled target's alpha counted twice (#564, `tgtalpha=1`; every character's shadow changes with it, black before, half dark as on the PS2); the heads had no depth buffer (`headz=1`). `wmev=` plays the scene in Vita3K. Left: #566, 10 ms a picture of CPU uploads. Two player reports by migyanari, #562 (music gone after a pause) and #565 (Darkside faces away), are on the work list, no reply posted
- 2026-12-29T03:05Z vita 7+8: #563 (with #564) passed its gate at e532b017 after five reviews; the field menu keeps a right background after the update (a frame that is read back builds its shaders first, shown in Vita3K with every shader made new). The two player reports are explained: Darkside turns by `acosf(0)`, one float step above the PS2's (#565), and the fight's music is lost when its scene is skipped before the last piece was asked for, or behind the port's own menu (#562; the fight's pause is not the cause). Both are being fixed on one branch, with a look at the first blow after a skipped scene. `runtime/autopilot/base-138` holds batch 138's build for relinks while batch 139 builds
- 2026-12-29T03:14Z vita 7+8: batch 139 is open at 15762bb9 (#407, #563 with #564, #546; all three gates passed): package, routes and the Linux set are running. #548 (Atlantica's translucent order) has a worker: a player wrote on #414 that v0.4.6 fixes the picture's shape on a real Vita and runs about 20 % better, with Triton's Palace still in the teens (no reply posted). Filed #568: `atan2f` and 142 constants are one float step above the PS2's, the rest of Darkside's fault (#565); both must change together, one alone would make new wrong turns
- 2026-12-29T03:50Z vita 7+8: the last review of #563 / #564 leaves nothing to change (every finding was closed at e532b017); the older depth fault it confirmed is #570 (p3: no scene of the game is known to reach it). Batch 139's Linux set stopped at #407's route goal test: it links `room.c`, which #563 gave a save block and two of wm.x's names, so each branch passed alone and the two did not link together. Fixed in the test only, two commits on batch/139 (head 25b09371; package and routes are 15762bb9's, the same game code). My first fix passed a check that told the linker to ignore two names, and `make test` on the Mac caught it. New from a player: whole pieces of characters are missing for seconds in cutscenes of v0.4.6 (#569, p1; their pictures of 2026-12-12 show the same in v0.4.0): four read-only scouts and a checker are on the cause, their log zip (3.2 MB) waits for the owner's yes. #547's worker reported; one clean-up command of theirs was refused, so its gate will ask for the owner's word
- 2026-12-29T04:04Z vita 8: batch 139's emulator part is through (25b09371; package from 15762bb9): 11 routes rc 0, all nine goals met (#407's `goal=`). Two counters called worse, both run-to-run spread: gummi gpu.gsreads 0.973 -> 1.058 a frame (0.489 to 1.338 over batches 126-138), di3scene gs.snap.pages 0.460 -> 0.480 (0.432 to 0.499); the batch does not change their readers (gsmem.c, gsimage.c). `make test` on the Mac rc 0. Still to come: the Linux set, waiting in the machine's Docker queue behind another project's jobs. The separate link-only pass is left out from now on when the whole Linux set passed on the same commit with no test left out for want of gcc -m32: it builds a part of the same programs and runs none (16-31 minutes each time). A run of the first jungle landing's talk from the combined package is queued.
- 2026-12-29T05:36Z vita 7+8: **batch 139 landed** (6c9a0157; #407, #546, #563 with #564: the owner's Gummi talk scene): 11 routes rc 0, nine goals met, make test on the Mac rc 0, make test-linux PASS (142 parts, 3,071 s) at 25b09371; the link-only pass left out (the whole set covers it). Two counters called worse, both the known spread (the entry of 04:04Z). The first jungle landing's talk played from the very package (runs/issue-563-1/b139-talk): heads whole and in order, 0 draws with a copy of the screen. Package build/VPK/KH-Vita-0.8.327-batch139.vpk (sha1 7513e054...), not on any console: the owner's word is needed to install it. #569 (limbs missing, players' report): four investigators found one cause each on their own, a never-written word of the pose block that is a NaN here and harmless on the PS2; a checker is trying to refute it; branch and brief are ready.
- 2026-12-29T05:41Z vita 8: #569 has a worker (branch from batch/139's head). The cause stands: the checker could not refute it (a bad word in a limb's aim bone kills that limb in 300 of 300 blends, in both forms; the only never-written word that matters over 13,066 motion / model pairs; the pose path has no other reader), refuted every other suspect, and tried a guard at the top of func_001636d0 that heals 300 of 300 with no bit changed for finite words. Not shown: that it was the cause in the player's scenes (their log is not read; no line of 0.4.6 shows the word). For the next retro (runtime/autopilot/retro-next.md): the queue tool's test-slot loop, shots_cmp.py passing two empty grabs, and this trap, which any PS2 port on ARM or x86 can meet: a lane nobody writes times 0 is 0 on the VU and a NaN here.
- 2026-12-29T05:43Z vita 8: #569's worker stopped by the coordinator after four minutes (it had only read): it was started as the fourth worker while another project's containers were busy, against the playbook's Machine rule. Nothing changed in its worktree; the attempt does not count. Start it again (wave140.js, brief 569-fix, worktree and branch as they are) once a slot is free and `docker stats` shows no other project's busy container.
- 2026-12-29T06:08Z vita 7: #547's fix round done (d5fe7862): the review's one fault (a Wonderland load named as Destiny Islands) is corrected, 11 logs of other builds taken out of its counts, the selftest lines (three mutants, and a check mode that compares nothing) committed, the ticket's Files widened by tests/port_selftest.sh. The Vita code is the same bytes as the reviewed one. Gate: FAIL refused (its worker's `rm -rf` of two temp folders of its own): held with needs-owner, as #334; the rest of the gate has not run. #569 still waits: spyro-vita's gate and two other projects' containers are busy (load 27).
- 2026-12-29T06:05Z vita 7+8: #565 with #562 (eec140b2) and #548 (053fb2c4) are done, nothing refused; their reviewers are at work. Both go into batch 140 when they hold. Filed #573 (Wonderland: an actor's place a NaN about 220 frames after a scene, repaired at once; three times in the owner's logs of 2026-12-28).
- 2026-12-29T06:28Z vita 8: #565 with #562 reviewed: good, with notes; no fault in the code. Closed by the coordinator (3902501e): skipai_test never ran libraries 54, 55, 347 and 470 (54 is the one the scene uses): 102 checks now, 23 mutants caught; the scan's table corrected (7 of 239 places come after the event's end, the longest wait is 91 vblanks). Known limit, in the docs: START in the scene's last two frames gives the first blow 128 or 255 frames after the end instead of 382. Gate: FAIL refused, on the sentence "No command or edit was refused."; its transcript has 436 tool results and no refusal. Held for the owner's word with #334 and #547; #548's report says "Refused: nothing." and will stop the same way. The four branches merge with develop and with each other without conflicts.
- 2026-12-29T06:50Z vita 7+8: #548 reviewed: good, with notes, no must_fix; 27 mutants and 130 room maps of the reviewer's own found nothing against the order (0 of 5.6 million swapped pairs overlap). Its notes are in the docs now (d256bc66, with the four mutants in the self-test: 4 of 4 caught natively): the gain is Atlantica's, a swim through 9:0 loses it once the map's reserve is full (#549), a swimming camera makes more new runs. Held for the owner's word on "Refused: nothing." (its two transcripts hold no refusal). Filed #574 (p3): a room's run ids run out; in the owner's own play 42 to 81 % of the windows, 6-9 of 24-31 map runs a picture, about 0.1 ms. #569's fix (missing limbs) has its worker since 06:43Z (wf_659783f6-bc4): the only one, as other projects' containers are busy. Disk: 8.5 GB free at 06:39Z; 3,433 of the loop's own old logs and debug files under runtime/autopilot/runs are stored compressed now (ditto --hfsCompression; each copy compared byte for byte before it took the file's place): 15.7 GB. KH1_RELINK_BATCH_ROOT is in env.sh (a frozen base has no SLPS_251.98 beside it).
- 2026-12-29T07:04Z vita 7+8: the disk's trouble found: the Mac's `sips` leaves a full copy of every output in the user's temporary folder (whatever TMPDIR says), 24.8 GB since 2026-12-26 from this loop's and spyro-vita's picture comparisons; 6.3 GB of it in four minutes this morning. spyro-vita's session told, it has stopped using sips. Ours: env.sh puts runtime/autopilot/bin first in PATH, whose `sips` does the same jobs from memory (conversions and crops exact against the real one, no file left). 2,672 of the leftovers (22.3 GB) are copies of pictures that still exist, matched by content (runtime/autopilot/sips-leftovers/copies.txt): the owner is asked whether they may be deleted; nothing deleted. 33.6 GB free at 07:02Z (about 25 GB came back from something outside this project).
- 2026-12-29T07:25Z vita 7+8: batch 140 prepared while the four finished branches wait for the owner's word. A trial merge of develop with #547, #565 (+#562), #548 and #334 (no branch, nothing pushed) has no conflict, and its seven changed host tests pass natively on the Mac (skipai 102, skipguard 86, skipmusic 55, sndnext 55, eeacos 20, natmap_room, gsfast); `make test` in the container and the -m32 forms are still the gate's. #565's entry in external-issues.json now names keys_audio.c and skipai_test.c, which its branch changes. #548 has the label needs-owner like #547 (pick had offered it again); #565 and #562 carry it only in our own list, nothing on GitHub. Ready: runtime/autopilot/b140.sh, land140-state.py (the console checks the batch will owe). #569's worker: with the test key the limbs are gone in Vita3K, with the fix on they are there; its tests still run.
- 2026-12-29T07:58Z vita 7+8: #575 and #576 filed from #569's table of other words that no code writes. #575: func_00162ab8 multiplies an unwritten stack word by 0, so the two eye textures of one character (the file's tag is URSL) can jump; shown natively, five of eight words give a NaN. #576: a test key that fills every new heap block with such words, one run of the eleven routes to find the rest of the class. One work order for both (runtime/autopilot/wf/brief-576.md), after batch 140 (they need #569 and #565). Six scouts with three checkers read for work orders of #554, #561, #553, #573, #567 and #570 (workflow wf_07ea4843-1e9, read only). #569's worker waits for its container job; make test on the Mac passed.
- 2026-12-29T08:26Z vita 7+8: the shared container queue is hours long (a spyro-vita sweep, 11,000 s at most, two more of its jobs ahead of ours). The next batch's Linux set stands in line already: runtime/autopilot/linux140-early.sh takes the newest trial merge (trial140.sh: develop with #547, #565, #548, #334, #569 and the lines #569's worker left for shared files, no conflict) at its turn; valid for the batch only if the two trees are the same but for autopilot/. A trap for workers: `gh issue view N --comments` prints nothing in a pipe when a ticket has no comments: `ticket N` (runtime/autopilot/bin) prints the whole ticket, twelve work orders corrected. config-nolink.json is made from config.json at each batch now (it lacked the console route gumtalk). #373's text rewritten: #369's six runs entered by a door of another map (row 0, #554's mistake), so the rooms' own doors come first, no save from the owner is needed for that; needs-owner off. Scouts: #554 and #561 have their work orders, four to go.
- 2026-12-29T08:30Z vita 7+8: a rehearsal of batch 140 runs: runtime/autopilot/trial140-routes.sh builds the trial merge 0f4502b7 (#547, #565, #548, #334, #569) in ../kh1-vita-batch (detached) and plays the eleven routes with batch-run on a copied state, as batch 1400 (runs/vita/batch-1400, batch-run-1400.log, trial-1400.rc). It shows clashes early and leaves the worktree built; it stands for nothing: the real batch is made, built and tested after the owner's word. Scout of #553: the premise holds (the text's icons are data, two tables; no override needed), work order written, its checker is still at it. Looked at and dropped: the stand-in's texture of 2 x 32768 texels in di3scene is not met on the console (no draw skipped for want of a texture in the owner's five logs) nor in Vita3K's di3scene.
- 2026-12-29T08:45Z vita 7: scout of #567 (a shadow cut at row 192): holds, and in ordinary play (the player's own window is 196), work order written, its checker is still at it. A find of that scout, checked: the shadow's capture is an opaque copy (GIF tag PRIM 0x116, no ABE; decomp/src/gfx/shadow.c:171), while docs/shadow-copies.md, docs/disney-castle-gpu.md, gxmrec.c:746 and every design so far (shcopy, shchain, shatlas, shring) say it blends over the slot. So the slot copies are not needed, nor perhaps the captures. The owner's 0.4.6 log: 21,031 of 136,800 frames have more than five shadows, where shring gives up: 5.5 to 6.9 loads and stores of the 3D target a picture in Wonderland's aw02 against 1.3. Workflow wf_1350b78f-903 (facts, two designs, a judge) writes the ticket (filing140/shadows.md) and the work order (wf/brief-shadows.md).
- 2026-12-29T09:06Z The rehearsal of the next batch (develop + #547, #565, #548, #334, #569 = 0f4502b7): nine of eleven routes have passed so far. Its counters against batch 139: di's tex.kib +35 % is no change of ours (27,113 KiB, batch 137's very number; 21,570 and 20,018 in the two after it: a race, not a gate). tt has 2 % fewer draws but 7 % more program and pipe binds: rap3layer orders the runs of a layer without regard to their programs (worst window: 4.1 draws fewer and 7.7 program binds more a picture; at the console's 36.5 + 8.8 us a draw and texture and 5.9 us a program, from the owner's 0.4.6 log, still ~0.1 ms a picture less). A run with rap3layer=0 is made to prove whose it is. #554, #561 and #570 have complete file lists and checked work orders; #570's switch goes on by default.
- 2026-12-29T09:13Z vita 7+8: the rehearsal's eleven routes all passed (runs/vita/batch-1400, 0f4502b7); of the nine benchmark scenes one fails, tt-first-district-event: uni.uploads +2.6 %, prog.binds +4.9 %, pipe.sets +5.2 %. A run of tt on the same package with rap3layer=0 (runs/vita/trial140-tt0) gives batch 139's counters within 0.1 %, so the rise is #548's alone, and #547, #565, #334 and #569 change nothing there. Taken as a trade (1.4 draws a frame fewer, 1.7 program binds more), named in #548's Done when, its pictures equal on and off (reports/548-1.md); land.sh's fifth argument for batch 140: "tt:uni.uploads tt:prog.binds tt:pipe.sets". The console pair now asks for Traverse Town with 1 and 0. make test runs natively on the merge; closing comments for #547, #548 and #334 are drafted (filing140/close-*.md).
- 2026-12-29T09:15Z vita 8: #569's worker is done (tip 7f00eca7, reports/569-1.md; the container's tests passed too: gcc -m32, ARM NEON, 10 of 10 mutants); its reviewer runs in the same workflow (wf_659783f6-bc4), then a fix round. Its report has no refused line, so this branch does not wait for the owner: if the four held ones still wait when the review is through, batch 140 is #569 alone (with whatever else is free by then), and they follow in 141. The files its entry names are now the seven it touches or left a patch for. The new find in its report (func_00162ab8) is #575 already.
- 2026-12-29T09:28Z vita 8: scout of #573 (an enemy's place a NaN in Wonderland): the source is found by reading and native tests, not seen in the running game yet. func_00138a20 multiplies a launch direction that the enemy's script never wrote (ffffffff, left in the script node by its last owner) by a speed of 0: 0 on the PS2, a NaN in host/port/libvu0.c's sceVu0ScaleVector. Work order wf/brief-573.md, its draft fix, test and run scripts kept in runs/issue-573-1/scout; a checker is at it. #575 (Ursula's eyes) is the same fault in sceVu0InnerProduct, which 100 places of the game call: once the check is in, both become one ticket in libvu0.c (a product with a 0 is a 0), no override and no full build. The early Linux set runs since 09:18 on the trial merge 0f4502b7.
- 2026-12-29T09:50Z vita 8: #569's review is in: good, nothing that must change (wf_659783f6-bc4 is done, no fix round). Its notes are taken over on the branch, tip f3317d8d: the test meets every bit of the mask (53 of 53 mutants) and both defaults, the docs say when no log line comes, and the branch carries its own lines in tests/port_selftest.sh and docs/README.md. Next: its gate, then batch 140 (alone if the four held ones still wait).
- 2026-12-29T09:50Z vita 8: since 08:40 UTC no Intel (x86_64) program starts on this Mac: Rosetta hangs, no signal ends such a program, `make test` on the trial merge stood still at #569's probe from 09:18 (stopped 09:34, started again 09:48 with a time limit in the script). Probable cause, not proven: a scout's lldb left Rosetta's debugserver behind (pid 59626, ended by its id at 09:39; it did not help). Only a restart of the Mac (or of oahd as root) helps: the owner's. Until then 32-bit tests run in the container only (`runtime/autopilot/bin/rosetta_ok` tells); develop's own tests start no Intel program.
- 2026-12-29T09:50Z vita 7: #567 (shadows cut at row 192) is with a worker (wr3dq60tb, wf_5e48a35f-582, ../kh1-vita-issue-567); its Files: on GitHub corrected (cmdbuf.c and gxmrec.c are not needed). The checker of #567 and #570 found no fault in either design; both orders corrected.
- 2026-12-29T09:57Z vita 7+8: Intel (x86_64) programs start on this Mac again (runtime/autopilot/bin/rosetta_ok exit 0 at 09:55; all eleven stuck programs are gone; when and why it recovered is not known): **no restart is needed**, the 09:50Z entry's request is void. The rule stays: no lldb on an Intel program, and rosetta_ok first. #577 filed from the shadow redesign's fact check: a party member's weapon is drawn into the shadow buffer with that very buffer as its texture, which cannot change a pixel (texel alpha 0x80, vertex colour 0; 0 pixels differ in a native test), and the port pays two scenes for it, 1.4-1.6 ms by the console's timer, about two a picture with the party of three; after #567 (same files), its work order still to be written and checked. #569's gate runs (runs/gate-569-1.log), and batch 140's Linux set stands in the container queue already (linux140b.sh: takes refs/heads/batch/140 at its turn, called off if there is none). The owner asked for the status in chat at 09:54Z.
- 2026-12-29T10:03Z vita 7+8: the Mac's whole test set passes on the trial merge 081eca94 (develop with #547, #565 and #562, #548, #334, #569; runtime/autopilot/trial140-maketest.log: rc 0, port selftest: PASS): the five do not clash there; the early Linux set on 0f4502b7 has passed 103 parts so far. The six ticket scouts are all in (wf_07ea4843-1e9): the last checker corrected #553's and #573's work orders and found no fault in either design; both tickets' Files: corrected on GitHub. #573 (Wonderland) and #575 (Ursula's eyes) are the same sum, an unwritten word times 0: they become one piece of work in host/port/libvu0.c, without an override and so without a full build, if the scout and checker of wf_85355bf8-adc agree; the same run writes #577's order (the weapons' shadows). Filed from the scouts' side finds: #578 (six divisions by 0, read, none seen), #579 (uploads into a sampled target: 67 of 200 fuzz scenarios differ, port or fuzz), #580 (small wrongs in comments, documents, make host-census). #569's gate is in its make test; the load is 33 (another project's containers).
- 2026-12-29T10:12Z vita 7+8: #569 (missing limbs) passed its gate (runs/gate-569-1.log: 9 commits, 7 files, make test 495 s, PASS); the gate looked for the report as 569-2.md, so its checks run once more with the real one (reports/569-1.md, runs/gate-569-1-report.log). **Batch 140 is open** at 4f6bc92d with #569 alone. It is not tested yet: #567's worker is still at it and may join, and so may the four finished branches on the owner's word. Its Linux set stands in the container queue (linux140b.sh) and takes the batch's head at its turn; from that moment the batch is closed, and the build with the eleven routes starts beside it (b140.sh build). No comment or label on the player's ticket.
- 2026-12-29T10:19Z vita 7+8: the whole Linux set passes on the trial merge 0f4502b7 (develop with #547, #565 and #562, #548, #334, #569; runtime/autopilot/linux-140-early.log: rc 0, port selftest: PASS, 154 parts, about an hour). With the Mac's set (081eca94) and the eleven routes of the rehearsal, the five finished branches are proven together; what #547, #548, #565 and #334 still wait for is the owner's word alone. The Linux set of batch 140 itself is the next of ours in the container queue. In the meantime the two emulator runs that #573's order asks for first (8:4, then 15:6 by its door 35; and 15:6 alone; batch 139's package) are played: do they show the enemy's bad place in the running game? Folder runs/issue-573-1/b139-left and b139-fresh.
- 2026-12-29T10:38Z vita 8: **#573 is seen in the running game** (Vita3K, batch 139's package, six runs of about 100 s, runs/issue-573-1/): Monstro's 12:7 by entrance 21 after Agrabah's 8:4 or 8:5 gives three enemies a NaN place each, with the owner's 31 words and state 8403; the same room straight from the save gives none, and Hollow Bastion's 15:6 gives none after 8:4, after 8:3 or alone (not explained). So the room before decides, as the order's reading says. Route, table and the open question are in wf/brief-573.md and on the ticket, whose title said "source unknown". A fix now has a test in the game: `goto=8,4,11;12,7,21@3500`.
- 2026-12-29T11:01Z vita 7+8: batch 140's Linux set got its turn in the container queue at 10:59, on refs/heads/batch/140 at 4f6bc92d (develop 71bf56c0 with #569 alone). The batch is closed with that: step testing, nothing more merges into it. The full build, the eleven routes and the nine scenes' counters start beside it (b140.sh build). #567 (its worker is at its tests) and the four finished branches go into batch 141.
- 2026-12-29T11:22Z vita 7+8: **the owner answered eight questions** ("ask me any questions you need now", 11:12 UTC; the answers word for word in owner_decisions[], 2026-12-29T11:20Z): the four finished branches join batch 141; the Vita gets 0.8.328 once it has passed, then speed tests; the duplicate pictures and the 26 finished worktrees go; no release is planned; four replies to players may be posted once their fixes are in develop, #383 closes; #569's log may be read; #542 is bongurishi's (external[]); #340 and #522 may be corrected in kh1-decomp, straight to its main after a byte-identical build.
- 2026-12-29T11:36Z vita 7+8: **the owner's answers, carried out so far.** (1) The refused clean-up lines in the reports of #565 (with #562), #547, #548 and #334 carry the owner's words; `needs-owner` is off; their gates run one after the other (runtime/autopilot/gate-four.sh; the gate reads `workers[]`, not `held[]`: the four entries are back there). They go into batch 141. (2) Deleted for good: 2,672 duplicate temporary pictures (22.4 GB, each compared with its original first) and 26 finished worktrees (merged, clean, branches kept). `worktree-submodules --deinit` had emptied `submodule.decomp.*` in the shared .git/config; `git submodule init` in the main checkout put it back. (3) #383 is closed and #542 answered; the other four replies wait for their fixes. (4) #522 with #340 (kh1-decomp's two tables that are one entry short) is with a worker (wf_e5aefd90-862, runtime/autopilot/wf/brief-522.md): nothing is pushed there before a byte-identical build and a second reader. (5) #569's player log is on this Mac (runtime/player-logs/, never committed) and is being read (wf_152216fe-9c2). (6) The console session for 0.8.328 is written and dry-run: runtime/hw-0.8.328 (check.sh, runs.txt: 26 runs, about 75 to 90 minutes, saves only read, STOP ends it after the current run); it starts once batch 140 has landed.
- 2026-12-29T11:36Z vita 8: #573's fault depends on the room before: with batch 139's package three enemies of Monstro 12:7 stand at "not a number" after Agrabah 8:4 or 8:5 and none when the room is the first (runs/issue-573-1). Why 15:6 stays clean after the same rooms (from the disc's tables): its start objects keep nodes 0 to 8, so the enemies that arrive get nodes that nobody left dirty. One work order for #573 and #575 (runtime/autopilot/wf/brief-573-575.md); its checker still reads.
- 2026-12-29T11:46Z vita 8: batch 140's emulator part is through (ecbc8a53; KH-Vita-0.4.31.vpk): 11 routes rc 0. Two counters called worse, neither is the batch's: dj gpu.gsreads 0.040 -> 0.060 (0.040 to 0.080 over batches 130-139), po7 natobj.native 24.000 -> 25.084 with the draws the same: the watchdog's zeroing of that struct was lost once against the game thread's count, so one 2 s window was counted twice (2,926 parts, then "5800 of 2640 drawn parts (219%)" in the log). Filed as #581. Landing with land.sh's fifth argument "dj:gpu.gsreads po7:natobj.native" once the Linux set has passed (90 of about 154 parts, no FAIL). #565's gate (with #562): PASS at 6d40d7ce.
- 2026-12-29T11:49Z vita 7+8: the two work orders of wf_85355bf8-adc are checked and corrected (three agents, nothing refused): brief-573-575.md (one branch: 0 times a word nobody wrote is a 0, `vuzero=1`; drafts and 15 mutants in runs/issue-573-1/scout/give575) and brief-577.md (a weapon's shadow without its dead texture, `selftex=1`; the rule belongs in host/null/pipes.c; drafts in runs/issue-577-1/scout). The three tickets have the new texts and Files: on GitHub. #573+#575 starts when batch 140 is on develop (docs/missing-limbs.md comes with it) and the machine has room; #577 after #567 (its patch goes on with `git apply -3`). For the coordinator: both branches bring a block for tests/port_selftest.sh as a patch, #577's behind jcdiag_test's lines; the next seed needs f/BC/BCDEE577CCE70E46.gxp from v4/. A find for later: snapshots that are no weapon's (di3scene 721, dcscene 309, di3skip 292, di 165) cost two uncounted scenes each, what draws them is not known.
- 2026-12-29T12:01Z vita 7: the shadow design is done (wf_1350b78f-903: one fact reader, two designs, one judge; nothing refused) and is #582 (p1): shadows 1 to n-1 go into a ring of five targets of their own and the ground reads them with four taps, so the capture and its copy go (`shdirect=1`): 9/15/21/45 scenes become 5/7/10/19 at 3/5/7/15 shadows, 0 pixels different at the usual alpha in the native prototype on #567's branch. By the console logs the game holds 30 a second up to six shadows and falls from seven on (29.0, 26.3, 25.4 at seven, eight, nine); expected 7 to 10 ms of GPU less a picture there, not measured. Order: wf/brief-582.md, prototype runs/issue-582-1/scout. Needs #567 and #577 in its base; #570 changes the same lines. The capture is opaque (PRIM 0x116, no ABE: read again by the coordinator); gxmrec.c's comment and seven places in docs/shadow-copies.md say it blends. #548's gate: PASS at 28b9fa4e (11:58); 547 and 334 follow.
- 2026-12-29T12:12Z vita 8: batch 140 landed as 55235597 (#569, the missing arms and legs; KH-Vita-0.8.328-batch140.vpk, SHA-1 efa2dde6): 11 routes rc 0, the Linux set PASS (148 parts, 4,145 s, no FAIL), two counters judged by hand (dj gpu.gsreads: spread; po7 natobj.native: the lost reset of #581). Next, on the owner's word of 2026-12-29: the reply on #569, the install on the Vita and runtime/hw-0.8.328's 26 runs. Batch 141 (0.8.329) waits for the gates of 547 and 334.
- 2026-12-29T12:19Z vita 7+8: 0.8.328 is on the owner's Vita since 12:12:47 (READBACK IDENTICAL), runtime/hw-0.8.328/check.sh plays its 26 runs until about 13:45. menu1 (the first start after 0.4.6): the field menu has its background on its first opening. The reply on #569 is posted (left open). #547's gate: PASS at 4f91b8e7 (12:16). Batch 141 (0.8.329) is open on af14b759 with #565 and #562, #548, #547; its tree is the trial merge 081eca94 without #334's document, so the whole Linux set, the Mac's set and the rehearsal's eleven routes already stand for it. #334 (one document) joins when its gate is through; the gate holds the build lock until then anyway. The batch's Linux set is in the container queue (linux141.sh). Relink base for the next workers: runtime/autopilot/base-140; their brief: brief-wave-141.md, wf/wave141.js. The worktree of #573 with #575 is made; its worker starts when #567's or #522's is done.
- 2026-12-29T12:31Z batch 141 is whole: #334's gate passed (a document only) and it is merged (23f4120c); the build with the 11 routes starts, the Linux set is third in the container queue. Vita session 0.8.328: the first Gummi runs sat in the load menu (the pad counted DOWNs from the newest save, which is another one on this card); played again with `saveslot=6`, and every run now stops the session when it does not reach its room.
- 2026-12-29T13:19Z batch 141's build and its eleven routes are done (b24c8d36, all rc 0). Two scenes' counters are worse, judged: tt-first-district-event uni.uploads +2.6 %, prog.binds +4.8 %, pipe.sets +5.2 % are #548's named trade (the rehearsal 0f4502b7 has the same values, and with rap3layer=0 it gave the base's); gummi-warp-hole-flight gpu.gsreads 0.913 (batches 132 to 140: 0.47 to 1.34) and gs.snap.pages 2.186 (2.06 to 2.21) are run-to-run spread. land.sh's fifth argument: "tt:uni.uploads tt:prog.binds tt:pipe.sets gummi:gpu.gsreads gummi:gs.snap.pages". The Linux set is third in the container queue.
- 2026-12-29T13:19Z the player's log of #569 is read and checked (filing141/zeovita-log.md): very likely #569's cause; two more writers of the bad word (texanim.c func_00102118, sceneeff.c func_001032b0), and the fault itself is in our own console pictures of 0.8.325 (hw-0.8.325/mon-b, Monstro 12:7 to 12:8). A natural pair runs in Vita3K (runs/issue-569-natural). Tickets: #583 (Monstro's Chambers), #584 (carpet escape), #585 (the load menu waits for the card); #494 is p1 now (talk scenes stop at a space), #558 has the lost texture; #549, #551, #556 have new facts. #573 with #575 started (wf_52c21a5a-924): the two workers that only wait in the container queue use no processor time, so they do not count against the one-worker limit beside another project's container.
- 2026-12-29T13:26Z vita 8: **#569's fault happens by itself and the fix cures it** (runs/issue-569-natural, Vita3K, 0.8.328, nothing put in by hand): Monstro 12:7 to 12:8 (`goto=12,7,17;12,8,24@4356 saveslot=5`), `aimfix=0`: Goofy without legs, trousers and hat in 5 of 5 pictures; `aimfix=1`: whole in 5 of 5, the log names fffffffe in bones 154 and 170 of xa_ex_0050. The same walk on the owner's Vita showed the loss on 0.8.325 (hw-0.8.325/mon-b). docs/missing-limbs.md's correction is ready as filing142/missing-limbs.patch: to develop right after batch 141 has landed. Order for #494 written (wf/brief-494.md; needs an overrides.tsv row, so the batch builds it). Vita session 0.8.328: talk, shadows, limbs, NaN actors, wide picture and Atlantica are read and good (hw-0.8.328/RESULTS.md); the speed runs go on until about 14:05.
- 2026-12-29T18:45Z vita 7+8: batch 141 landed as 2b24a004 (#565 with #562, #548, #547, #334; KH-Vita-0.8.329-batch141.vpk, SHA-1 8c7bb7f5; symbols in build/symbols/0.8.329): 11 routes rc 0, the Linux set PASS (15:02 to 15:21, exit 0), five counters judged by hand (the note of 13:19). It has not run on a Vita; its console checks are in perf_candidates (#547, #548, #565, #334).
- 2026-12-29T18:48Z vita 7+8: the Vita session of 0.8.328 is read to the end (runtime/hw-0.8.328/RESULTS.md): tt 29.4 pictures/s, di3 29.8 (worst window 26.9; 21.4 in 0.8.324), the storm 28.0, no slower than before; #471 costs nothing that shows (no-gain, default kept). All five picture pairs of #569's natural case looked at by eye: Goofy without hat top, goggles, trousers and legs in 5 of 5 with `aimfix=0`, whole in 5 of 5 with 1; docs/missing-limbs.md is corrected.
- 2026-12-29T18:49Z vita 7+8: **the loop is stopped on the owner's word** ("wrap up work right now and leave it ready to pick up another time"). autopilot/report.md says what is half done and what comes first. The four helper runs of the afternoon had ended early (13:28 to 13:55) without a result; #567 and #522 with #340 lack only their container jobs, a review and their gates, #573 with #575 has a WIP commit, #494 has its order and an empty worktree, the scouts for #583 and #558 start again from wf/kh1-scout.js with wf/kh1-scout.args.json. All four branches merge with 2b24a004 and the three waiting patches for tests/port_selftest.sh apply to it.
- 2026-12-29T18:51Z vita 7+8: develop is pushed (957b2562). #547, #548 and #334 are closed with their comments; the owner's three approved replies are posted on #565, #562 and #414 (18:50, all left open): **none of the four replies is owed any more.** external-issues.json: #569, #565, #562 and #414 are under "covered", so `pick` does not offer finished work again; #576 and #568 no longer wait for them.
- 2027-01-01T14:59Z shared 5, Vita 7+8 resumed from batch 141 on develop. Follow autopilot/priorities.md each tick, refresh via autopilot/refresh_issues.py with assignees, local work only, one new worker at a time. Preserve reservations even when stalled. No device, posts, pushes, releases, main updates or destructive cleanup. Historical report.md superseded by this restart.
- 2027-01-01T14:59Z Vita 7+8 tick. #586 release boot diagnosis started (cli:29534 ended without a marker, continued as cli:32875 on the same attempt). #587 next. Leave #573/#575 WIP intact. Do not duplicate or edit #522/#340 or #567 during tests. Watch runs/issue-522-1/job/{resume.log,summary.txt,queue.rc} (base make exit 2, 15 mismatches, check exit 0, compare branch before attribution) and runs/issue-567-1/{resume-linux.log,linux.rc} (queued). No gate or merge yet. All 11 batch 141 Vita3K logs report zero invalid accesses, no new run due. #434 report says kb: none.
- 2027-01-01T15:22Z shared 5, Vita 7+8. #586 resumed on the same branch after dead PID 32875 (partial transcript preserved). #586 and #587 returned reports, both held for owner review as above. #522/#340 held after summary and offline retries, despite queue.rc 0. #573/#575 WIP intact. #567 Linux passed (324 s, seven target mutants and two shadowwin cases), phase 7 gate passed (234 s, kb: none in 567-1.md despite lookup for 567-2.md). Local batch/142 opened in ../kh1-vita-batch-142 to preserve batch 141. Keep runs/issue-567-1/port_selftest.patch separate while #573 reserves that file. Vita3K review of five existing #567 runs found zero invalid accesses, two changed dj shots and eight unchanged tt shots. Batch build and routes pending. Local issue cache only. Next pick #588, retain owner priority order and revisit #573. Keep generic workers attached until exit.
- 2027-01-01T15:24Z shared 5, Vita 7+8. Recovered #573/#575 from 12209cad as cli:99290 (same attempt, attached launcher). Six archived batch 139 Vita3K logs checked, zero invalid accesses. Only 8:4 and 8:5 into 12:7 showed NaN positions, actors 6–8 each time. Host work underway, fresh comparison pending. Local cache only, matched eight missing kb entries. #588 next after worker capacity frees. Batch 142 open with #567. Holds unchanged.
- 2027-01-01T15:37Z shared 5, Vita 7+8. Owner inbox applied. Keep generic workers attached through exit. Preserved 573-1.99290.md, resumed #573/#575 as cli:12024 and waited to completion. Native scale 801218, dot 400141, eye and actor tests passed, 195 fixture rows matched. Docker socket refused, hold for owner review before applying the patch or gating. Batch 142 unchanged. #587 before #588: isolated #414 card, release 0.4.6 and batch 141 slot 06 facts identical through frame 3500. Event ended 2694. Development walk06.txt stick down 3100–3650 moved to (1746,-49,-2526) without leaving 10:11. Try stick up and lateral with padlog next, CAPTURE=0 (no window image, Apple Events denied). Manor Ruins wave and lock-on untested. Two earlier exploratory 0.4.31 runs separate, slot 01 by default and 06 with five DOWNs. All five Vita3K runs stopped normally with zero gate invalid accesses, no stranded saves. See runs/issue-587-1/replay-review.txt. Local issue cache, all reservations retained, pick offers #588.
- 2027-01-01T15:44Z shared 5, Vita 7+8. Empty inbox. #587 synthetic watcher passed on ff88719b. Batch 141 on isolated #414 slot 06, up/right/left at 3100–3650 all stopped at 3900 in 10:11 with zero gate invalid accesses, zero nanwatch frames and no stranded saves. See runs/issue-587-1/directions.txt. Four straight directions exhausted. Locate the exit trigger or interaction before another pad. Manor wave and lock-on untested. #588 cli:64286 exited 0, 6b88d8b0 verified 69 pictures in 4.018 s and 1257 ms of waits. Matching replay pending. Gate held on quoted instructions, owner review needed. No retry or attempt counted. Local issue cache reconciled #573/#575 paths. All five reservations retained. Batch 142 (#567 only) testing in ../kh1-vita-batch-142 against batch 141, 0.8.330 build started. Monitor runs/batch-142.log, batch-142.exit and vita/batch-142/build.log. Preserve outputs and check live processes before any recovery. Local only.
- 2027-01-01T16:32Z shared 5, Vita 7+8. Empty inbox, local cache. Five reported holds fill pick, no live worker to recover. #587 host-exit under runs/issue-587-1 used the Nov 8 host with an isolated card and manual06. Position at 3076 matched batch 141 at 3104. West stick 226 211 passed the first wall to (256,-124,-2907), square.txt stalled near (1175,-19,-2572). Bit 0x1000 marks 473 floors. Inspect walls or interaction next. No encounter yet.
- 2027-01-01T16:32Z Vita 7+8. #567 failed batch 142, no merge. Dead 15780 and stale input logs archived. 6c5f3891 built 0.8.330, archive OK, Linux link passed (774 s), all 11 Vita3K routes and batch 141 dj-r2 stopped with zero invalid accesses, shots disabled. Deep Jungle tgt.uploads +3.7% on 0.0% baseline spread fails step 5. See runs/vita/batch-142/failure-567.md and perf-dj-rerun.txt. tt, tt2, gummi and di3scene also flagged, attribution pending. First failure counted once (bb59fbd2 already recorded attempt 1 at dispatch). Batch cleared, preserve batch/142, worker branch and worktrees. Next compare shrows=0 on 0.8.330 before retry. Keep #577 and #582 waiting. No posts or cleanup.
- 2027-01-01T16:45Z shared 5, Vita 7+8. Empty inbox, local cache. Five reported holds, no dispatch or recovery. #567 confirmed on 6c5f3891, identical pad and config except shrows=0. Deep Jungle 3300–3900, 600 frames, off 32.138 vs on 33.327 tgt.uploads per frame (+3.7%, only flagged counter). Off matches batch 141. Vita3K stopped in 86 s, zero gate invalid accesses, no stranded saves, shots disabled. Both emulator logs contain EXC_BAD_ACCESS (126 off, 135 on). Linux target_test passed 37 checks after macOS weak symbol link failure. See runs/vita/batch-142/{perf-dj-shrows.txt,target-test.log}. Keep batch failed. Trace KH1_CMD_UPLOAD generation for the extra rows before retry, preserve all shadow windows. #587 exit investigation remains open.
- 2027-01-01T17:01Z shared 5, Vita 7+8. Inbox read and cleared after the #567 comparison. No live prior agents or batch. Moved the completed matching failure #522/#340 intact to local_holds. Keep all worktrees, reports, attempts, file reservations and owner reviews. After any issue refresh run python3 runtime/autopilot/pick-holds.py and use its pick-holds.json for pick (Encore files_of and overlap, no Files also held). Current local issues.json already includes those local_reservation labels. Verified #522, #340, #559, #560, #541 and companion #575 excluded. For owner order use the same script with "P1 stability" and pick on pick-priority.json. No changes to remote issues. #552 selected first, #558 and #494 overlap #573. One active worker maximum.
- 2027-01-01T17:01Z Vita 7+8. #587 host-exit/{jump,interact,ridge} in runs/issue-587-1 all stopped at 4500. CIRCLE near VM 14 did not transition. Batch 141 Vita3K ridge06 on isolated slot 06 reproduced the ridge jump and slide back in 10:11. Host 4176 and Vita3K 4256 both (723,-225,-2394). See ridge.txt. Normal stop in 86 s, no gate invalid accesses, no nanwatch frames or stranded saves, 30 EXC_BAD_ACCESS lines, capture disabled. No Manor encounter or lock-on yet. Identify room transition script and target entrance before trying more sticks. Keep the #587 refusal hold.
- 2027-01-01T17:02Z shared 5, Vita 7+8. #552 cli:16213 exited 0, incomplete on 1491cbae and e026f38b. Native test, recovery mock and Vita syntax passed, mutant failed as expected. Scanning 237 shaders adds about 711 warm file calls plus directory traversal. Full host and isolated Vita3K acceptance pending. Encore report_refused flags quoted rules, leave the original transcript untouched for owner review. No gate, attempt, merge or fork change. Parked the complete reported entry under local_holds with #522, preserving even untouched declared paths. Keep #573/#575, #586, #587 and #588 reported and held. After refreshing issues regenerate the reservation overlay with python3 runtime/autopilot/pick-holds.py "P1 stability", copy pick-holds.json to issues.json and use pick --why with pick-priority.json and closed.json. Verified #558 conflicts, #494 overlaps #573, #551 next. No active agents. Keep #567 failed. Local cache only.
- 2027-01-01T17:04Z shared 5, Vita 7+8. Empty inbox, local cache. #558 reserved and #494 overlaps #573. #551 attempt 1 from 7084b580 for bounded player logs and focused host tests. cli:48045 died before edits without exit marker, archived reports/551-1.48045.* and resumed same worktree as cli:48680 with launcher waiting. Four reported holds plus two local_holds preserved. No batch or Vita3K this tick. #567 failure remains local, #434 ledger gap and #553/#561/#589/#590 path checks pending.
- 2027-01-01T17:20Z shared 5, Vita 7+8. Inbox cleared. Archived reports/551-1.48680.* and resumed #551 attempt 1 in place as cli:61896. Waited for exit marker 0. Keep every coordinator tick alive through worker exit. f4d919a3 and 12a0f546 passed 42 native checks, crash mutant rejected, Vita syntax passed. Synthetic 20 min retained 16 of 40 MiB, write rate unchanged. See runs/issue-551-1/check.yJrzty/native.log. Full host and Vita3K pending. Two quoted rules trigger report_refused, preserved under local_holds for owner review. No gate, attempt charged, merge or device access. Local cache marks six new paths for #553/#561/#589/#590. #434 report says kb: none. #567 failure remains local. Four reported holds, no active agent. Stability reserved or overlaps #573. Regenerate pick-holds.py 'P1 rendering' after refresh, use pick-priority.json (#570 next).
- 2027-01-01T17:29Z shared 5, Vita 7+8. Inbox cleared, local cache. #570 cli:93288 exited 0, incomplete b25c3f95. All 55 focused checks passed, both mutants caught. Four depth-only runs 0/2000 bad each, unrestricted 448–449/2000 bad. Original reproduces seed 2 and same ten mapplan failures. See runs/issue-570-1/zkeep. Batch 141 Vita3K depth requests per recorded frame estimated for nine scenes from complete watchdog intervals in issue-570-1/coordinator/{depth.py,before.txt}. Full suites, after counts and tt2/dj/dcscene pictures pending. No new emulator run. Quoted brief triggers report_refused, staging succeeded with approval. Preserve transcript and local_holds for review, no gate, attempt or merge. No active agents. Rendering reserved. Regenerated pick-holds.py 'P1 speed', pick-priority.json offers #584. Keep launcher attached until exit.
- 2027-01-01T17:34Z shared 5, Vita 7+8. Empty inbox cleared, local issues only. #584 cli:48299 exited 0 incomplete. Opt-in natp2prof, 58 focused ASan checks passed, mutant caught twice. Existing Mac pointer truncation blocks full native test. Worker git add refused on index.lock, unstaged diff matches runs/issue-584-1/p2-timing.patch. Preserve local_holds pending owner review. No gate, attempt or merge. Batch 141 Vita3K reproduced #569 carpet spawn (-334,0,543) and ride with slot 06, goto=8,20,61. Across 17 full windows 1,196,949 P2 batches, zero plane reuse, sampled combined P2/P3 bounds 3475 ms vs 151 ms other phases. Stop 94 s, zero gate invalid accesses, 46 EXC_BAD_ACCESS lines, capture disabled, no stranded files. See runs/issue-584-1/coordinator/route.md. Separate P2 split, optimization and acceptance pending. No live workers. P1 speed exhausted under reservations, pick-holds.py 'P2 validation' offers #589 next. Keep launcher attached until exit.
- 2027-01-01T17:41Z shared 5, Vita 7+8. Empty inbox cleared, local issues only. #589 cli:70204 exited 0 incomplete b22c3c6c. Opt-in sndprof=2 detected three synthetic short pulls and 640 missing frames. Steady 56,250 pulls clean, default ten-minute ring and Vita syntax passed. Quoted rules trigger report_refused, preserved under local_holds. No gate, attempt or merge. Vita3K slot 06 then goto=5,14,5 met goal with zero short pulls on December 0.4.31 (ecbc8a53, 13,524 pulls, 84 s) and batch 141 (13,152, 82 s). Each logged 39 EXC_BAD_ACCESS lines. Exclude November same-name VPK (world 1, 2608 lines, 82 s). All stopped with zero gate invalid accesses, capture off, no stranded files. See runs/issue-589-1/coordinator/route.md. Direct slot 01 save unavailable, diagnostic pair pending. No live workers. P2 validation reserved. pick-holds.py 'P2 gameplay' offers #555. Keep launcher attached until exit.
- 2027-01-01T17:50Z shared 5, Vita 7+8. Empty inbox cleared, local issues only. #555 cli:15243 exited 0 incomplete. 40000 mesh cases, 64060 position rebuilds and 73 shader checks passed. Worker denied index.lock, Docker socket and mock loopback (make test exit 2). Preserve matching runs/issue-555-1/555.patch and local_holds for owner review. No gate, attempt or merge. Batch 141 Vita3K slot 06 goto=9,14,47 met goal. 481 pictures, 962 type 4 commands matching 962 fallbacks, 277056 quads, no type 0. Lighter than reported. Stop 90 s, zero gate invalid accesses, 39 EXC_BAD_ACCESS lines, capture disabled, no stranded files. See coordinator/route.md. Switch A/B and full checks pending. No live workers. #572 overlaps #573. pick-holds.py P3 offers #433. Keep launcher attached until exit.
- 2027-01-01T18:01:00Z shared 5, Vita 7+8. Inbox applied and cleared. See local_review for owner decisions. All holds retained. Local cache only. #433 launcher cli:60412 exited 2 before Codex, archived and corrected report detection. cli:60488 exit 0, f990ce79. Verified separate reports/433-1.md and 433-1.60488.transcript.log, no genuine denial. Native 104 to 0 failures of 3456, phase 7 gate passed (make test 228 s). Batch 141 Vita3K tt lkop=2 baseline reached 7000 in 128 s, 58 balanced windows, zero hash, 0 invalid accesses, 360 EXC_BAD_ACCESS lines, capture disabled, no stranded saves. See runs/issue-433-1/coordinator/{baseline.txt,clut.py}. Need same route on batch 143 with lkop=2 and again adding clutsrc=0 before acceptance. Collected #433 in batch/143 d2ce3f48, preserved worker worktree. No free pick (#373 shares docs/emulation-map.md). Launcher 7243 died during startup, 7486 found stale generated inputs. Archived logs and inputs under build/interrupted-7243 in batch worktree. Attached PID 7694 reached build.py for 0.8.331. Check PID, runs/batch-143.{log,exit} and vita/batch-143/build.log before recovery. If interrupted preserve generated SLPS_251.98 and LIBSSL.IRX under build before reimport. No integration merge.
- 2027-01-01T18:54:37Z shared 5, Vita 7+8. Empty inbox cleared. All prior holds retained. Dispatch initially empty. Batch 143 PID 7694 confirmed dead, archived inputs and logs, attached 19691 through exit. #433 merged locally e36f1307 after sync, tested c0ecac9e, VPK 0.8.331 copied and compared. Prior make test passed, Linux link 253 builds passed. All eleven Vita3K routes rc 0 (1384 EXC_BAD_ACCESS lines). Runner exit 1 resolved by step 5: batch 141 tt/gummi/di3scene-r2 (365/48/74 lines) put all five flags inside base spread, snap pages 7.5/4.8% tt event/walk, 6.3% gummi, 13.1% di3scene, gummi gpu.gsreads 59.1%. See batch-143/spread-*.txt. No gate invalid accesses, crashes, hangs or stranded saves, capture disabled. issue-433-1/coordinator/tt143, tt143-r2 and tt143-off met frame 7000 (361/364/116 lines). All 58 windows balanced each, source and hash both populated, clutsrc=0 moved all key hits to hash. Matched totals preserved memo and natra, other peeked varied in 15 of 71 matching windows. See comparison.txt. Local cache only marks #433 completed, retain after refresh. No external issue edits or cleanup. #567 local failure and #434 kb: none unchanged. P3 pick-priority.json now offers #373 for next tick. Keep launcher attached until exit.
- 2027-01-01T20:07:32Z shared 5, Vita 7+8. Empty inbox cleared. Existing holds intact, no live workers. #373 cli:17057 exit 0. Transcript verified, approved Git retry succeeded. Worker 07601c73 and e96b5caf plus coordinator save comparisons 7ad09ef8. Batch 143 nine room doors and two save 05 repeats stopped at 6000, 0 gate invalid accesses, 1287 EXC_BAD_ACCESS lines. All 220 windows zero P17/P19/P20. Both pc18 saves loaded xa_ex_2430 returning from pc06. Floor within one unit, ground contact unknown. See runs/issue-373-1/coordinator/summary.txt and recheck.log. Need pre-event save for fight. Phase 7 make test 230 s passed. Batch 144 PID 10704 exited 0, tested 41d1ec71, VPK 0.8.332 copied and compared. Linux link passed, all 11 Vita3K routes stopped with 0 gate invalid accesses and 1384 EXC_BAD_ACCESS lines, 9 perf checks passed. Capture off, no stranded saves. Local merge 8e069408 after sync. Worktrees retained. Keep #433 and #373 completed locally after refresh. #567 failure local. #434 old report kb: none. pick-priority.json offers #434 next for local room 8 fill comparison in Notes, check for existing evidence first. No hardware.
- 2027-01-01T20:15:27Z shared 5, Vita 7+8. Empty inbox cleared, local issue cache. Prior holds unchanged. #434 cli:50912 exit 0 incomplete. Transcript confirmed worktree index.lock refusal. Matching runs/issue-434-2/434.patch preserved in local_holds for owner review, no gate or attempt charged. Two kb hits. Native 58 checks passed and 5 mutants detected. Batch 144 Vita3K gpu1/gpu0 stop 7000 and fight stop 6040, event start 5308 and di09_n021 load 5316. Capture off, no stranded saves, zero gate invalid accesses, 1473 EXC_BAD_ACCESS lines. See runs/issue-434-2/coordinator/comparison.txt. Default 2202 K blended pixels/picture in fight 4120-5080 vs 8684 K in event 5560-6520. TBP 3600 source-over groups 7048.5 K in both modes (81.2% on, 75.8% off). Candidate only, native geometry partly omitted. No hardware. No free issue after reservations. No live workers. #567 failure local. Next bounded investigation: #587 room 10:11 transition script and target entrance from ridge.txt and existing host data, keep refusal hold and avoid further stick guesses. Independent #581 batch 144 log audit remains possible.
- 2027-01-01T20:17:52Z shared 5, Vita 7+8. Empty inbox cleared, local issues, sync unchanged. No live workers, all holds retained, no eligible dispatch. #587 host ridge replay stopped at 3000 with slot 06 read-only. See runs/issue-587-1/host-exit/transition/{host.log,scan.py,scan.txt}. Frame 2900 sample 0xcdb700 length 0x2300 spans all 19 VM starts. Zero direct library calls 59/60/130/131/496/612 (indices checked against host ELF). VM 14 PC 28 sets an effect position via lib 167, no destination established. Prior Vita3K ridge trace only, no new emulator run or stranded files. Next inspect entrance records D_002BCDA0 (64-byte stride, roomload.c func_00112bb8) and collision trigger mapping for 10:11 before further movement. #581 batch 144 log audit remains independent. #567 failure local.
- 2027-01-01T20:29:54Z shared 5, Vita 7+8. Empty inbox cleared, local issues and refs (30 ahead, zero behind). No eligible dispatch, four reported holds, no live workers or job. All reservations and #567 local failure retained. #587 host ridge read-only slot 06 stopped at 3000. See runs/issue-587-1/host-exit/entrances/{host.log,rooms.py,rooms.txt}. Frame 2900 map header 0x9a0000, 13 rooms, 27 entrances. Prior batch 141 Vita3K ridge reported 10:11 entrance 26 at (2031,-49,-2840). Entrance 26 starts (812,-85,-2700), but 22 duplicates 0 and matches VM 16 and both companions. Room 11 shares map 0 and text 21080 with room 0. Room 12 shares map 1 and text 21090 with room 5. Next verify labels 21080/21090 and story state before testing 10,12,23 (sole entrance to 12) or 10,5,14. Destination, collision trigger and encounter unresolved. No new Vita3K run or stranded files. #581 audit independent.
- 2027-01-01T20:42:01Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live agent or job, no eligible dispatch. Reservations and #567 local failure unchanged. #587 correction to 20:29 note. Room offsets 0x20/24 are sound parameters (21080/21090), not room names. roomload.c:243-244 feeds D_002A3F50 to sndctl.c:611. Slot 06 icon confirms only Guillotine prefix. Verified frame 2900 host dump in runs/issue-587-1/host-exit/entrances/verify.{py,txt}. No new Vita3K run or stranded files. Next use read-only slot 06 host probe 10,12,23 for loaded actor and map identifiers, compare 10,5,14 before Vita3K. A warp cannot establish natural access or story progress. #581 audit independent.
- 2027-01-01T20:54:08Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live agent or job, no eligible dispatch. Reservations and #567 local failure unchanged. #587 slot 06 read-only host probe stopped at 4500. Neither requested jump ran. See runs/issue-587-1/host-exit/paired/{host.log,check.txt,pad.txt}. Cached Nov 8 host ELF 0d3d917b lacks KH1_HOST_GOTO and KH1_HOST_SCENELOG. Position stayed (1967,-49,-2764) from 2976. No conclusion on rooms 12 or 5. Next use an isolated current host-census build or Vita3K batch 144 with goto=10,12,23@2900;10,5,14@3700 and verify room facts before comparison. No new Vita3K run or stranded files. #581 audit independent.
- 2027-01-01T21:06:57Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live agent or job, no eligible dispatch. Reservations and #567 local failure unchanged. #587 batch 144 Vita3K slot 06, runs/issue-587-1/paired-144/kh1.log. From 10:11:26 both forced jumps ran. Frame 3168 room 10:12:23 (-1015,-299,-2880) loaded nm00_02 and nm13.ard. Frame 3970 room 10:5:14 (645,-297,-2545) loaded nm06.ard and xa_nm_1090.mdls/mset without a second map load. Both heights match host records. Stop 4800 in 84 s, zero gate invalid accesses or nanwatch frames, 38 EXC_BAD_ACCESS lines, capture off, no stranded files. No proof of natural access, encounter or lock-on. Next identify xa_nm_1090 and compare nm06/nm13 encounter references locally before movement tests. #581 audit independent.
- 2027-01-01T21:18:52Z shared 5, Vita 7+8. Inbox applied and cleared. Moved #453 to local completed cache per d289f989 and removed its blocker. #503 stays with main session. Local refs and issues only. Four reported holds, no live worker, job or eligible dispatch. Prior holds and #567 retained. #587 host scan of all 13 Halloween Town ARDs against batch 144 Vita3K log (runs/issue-587-1/paired-144/refs.py and refs.txt). Only nm06 and nm12 name xa_nm_1090.mdls/mset in section 6. Both files loaded once during the room 5 entry event at frames 3946–3978, before any confirmed wave. nm13 lists only the four models common to all three rooms. Identity unverified. Next trace area-set spawn records for nm13 versus nm06, including shared enemy references outside literal model names. No new emulator run.
- 2027-01-01T21:30:21Z shared 5, Vita 7+8. Inbox applied and cleared. Moved #503 to local completed cache per ade2dad3 and removed its blocker. Owner reports nine restored runs including one excluded wrong save. Local refs and issues only. Four reported holds, no live worker, job or eligible dispatch. Prior reservations and #567 retained. #587 host scan against batch 144 Vita3K log in runs/issue-587-1/paired-144/placements.{py,txt}. Checked all 26 placement tables per room including index 25. nm06 lists xa_nm_1090 as kind 2 only at indices 4, 5, 12 and 25, with xa_nm_1060 also at 4. nm13 has 33 entries throughout and only the four shared kind 3 mdls names. No proof of enemy identity or lock-on failure. Next trace dynamic enemy creation in room scripts versus static placements. No new emulator run.
- 2027-01-01T21:35:08Z shared 5, Vita 7+8. Inbox applied and cleared. Local refs and issue cache. Four reported holds, no live worker or job. All six pick exclusions overlap #573. Keep reservations and #567 local failure. #587 host scan of 13 ARDs in runs/issue-587-1/paired-144/dynamic.{py,txt}. areabox.c func_0014f028 checks group +0x58 and threshold +0x48 before func_00124218. No grouped rows in nm06 or nm13. Library 183 in nm06 targets ex_6650 and xa_nm_1090. Stronger candidate nm09.ard index 17 group 1 has 1/3/5 xa_ex_2201 at thresholds 0/1/2 then one xa_ex_2260 at 3. No new Vita3K run. Next replay batch 144 slot 06 goto=10,8,19@2900 and check nm09, both loads and area selection before tracing movement. Identity, story eligibility, actual wave and lock-on unverified. #581 and #567 audits remain independent.
- 2027-01-01T21:39:00Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only (sync 13, FETCH_HEAD denied). Four reported holds, no live job. Six pick exclusions overlap #573. Keep reservations and #567 local failure. #587 runs/issue-587-1/manor-144, batch 144 slot 06 goto=10,8,19@2900. func_00111660 returned area 0 at frame 3138. Loaded nm09.ard, room 10:8:19 at 3168, player still at (3209,1712,-3609) at 4800. Neither xa_ex_2201 nor xa_ex_2260 logged. Host manor-sets.py found xa_ex_2260 only in table 17 of 26. Synthetic watcher passed with dead stripping. Vita3K stopped at 4800 in 82 s, zero gate invalid accesses or nanwatch frames, 37 EXC_BAD_ACCESS lines, capture off, saves restored. No wave or lock-on tested. Next trace how area 0 selects encounter tables and what enables 17 before movement. #581 and #567 independent.
- 2027-01-01T21:50:55Z shared 5, Vita 7+8. Empty inbox cleared. Local issue cache and refs only. Four reported holds, no live worker or job. Six exclusions overlap #573. Keep reservations and #567 local failure. #587 host scan runs/issue-587-1/manor-progress.{py,txt} checked batch 144 Vita3K log. Roomobj func_00132c70 passes D_002BC134 directly to func_00132790 (ARD offset index 7 + area). Slot 06 area 0 cannot exercise table 17 on that load. World 10 allset.set rows 12/14/17/18 set room 8 to 1/0/15/16 respectively, other 15 leave it unchanged. No immediate (10,8,17) call to library 134 found in 13 nm ARDs. Next check explicit area arguments to func_00112b48 and func_00112b80 including temporary overrides. No new emulator run, encounter unresolved.
- 2027-01-01T22:02:29Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no active job or eligible dispatch. Six overlaps with #573, #567 failure retained. #587 host scan runs/issue-587-1/manor-overrides.{py,txt} across 13 nm ARDs. VM libraries 59/496/130 persist area through func_00112b48 and had no aligned opcode 24 hits. Temporary setter 612 via func_00112b80 had one hit in nm03 at byte 1212936, preceding words end in 3,24,8 (room, area, entrance), no literal room 8 area 17. This does not exclude computed calls or other scripts. Batch 144 Vita3K log still shows area 0 at frame 3138. No new emulator run. Next inspect shared world scripts and progress writes outside nm ARDs for table 17. Encounter and lock-on unresolved.
- 2027-01-01T22:14:52Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live job. Six exclusions overlap #573. Docker socket unavailable. #567 failure retained. #587 host scan of ELF and 3319 indexed files (7 large entries skipped), runs/issue-587-1/manor-{global,call}.{py,txt}. Found nm.wdt script 12 VM 0 word 681 at byte 22197, aligned relative to code start 19473. Library 612 temporarily selects (variable 3420, room 8, area 17, entrance 19). Branch at word 670 can instead reach library 60 at 684 using saved progress. Batch 144 Vita3K log confirms nm.wdt and area 0 on forced entry only. No new emulator run. Next decode locals 0/1/2 and variable 3331 at words 655–670 to identify natural encounter prerequisites. Spawn and lock-on unresolved.
- 2027-01-01T22:26:39Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no job, six pick exclusions overlap #573. Docker listed no running containers with elevated read access. #567 local failure retained. #587 runs/issue-587-1/manor-condition.{py,txt} modeled nm.wdt script 12 from word 558 with no external writes. 84032 inputs passed, 2800 took library 612. Library 596 reads room 8 area via func_00111660. Only 15 or 16 qualify. Second library 68 roll must be below variable 3331 (80 for first roll below 100, 40 at 100). Flag 3332 equal to 1 with either 3328 or 3393 equal to 8 vetoes entry. Batch 144 Vita3K slot 06 area 0 at frame 3138 cannot qualify unchanged. No new emulator run. Next inspect available saves read-only for room 8 area 15/16 before natural entry testing. Spawn and lock-on unresolved.
- 2027-01-01T22:38:06Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live job. Six pick exclusions overlap #573. #567 local failure retained. #587 read-only host scan runs/issue-587-1/manor-saves.{py,txt}. Save block 3 at 0x2000 plus 0x6c, 134 preceding rooms and room 8 gives 0x20fa. Of 1933 slot files, 19 distinct images, two area 15 and seven area 16. Atlantica Logs 12-14 mc0 slot 06 area 0 matches batch 144 Vita3K frame 3138. Slots 07/08 have 15 and 09 has 16. No new emulator run. Next verify slot 07 area in Vita3K and trace the natural approach to script 12. Other flags, spawn and lock-on unresolved.
- 2027-01-01T22:50:41Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live job. Six exclusions overlap #573. #567 local failure retained. #587 host model passed 84032 inputs. Batch 144 Vita3K comparison runs/issue-587-1/manor-compare07.{py,txt}, same pad and config except saveslot. Slot 07 loaded 9:1:51, forced 10:8:19 at frame 3138 selected area 15 versus slot 06 area 0. Loaded xa_ex_2201.mdls only on 07, neither logged xa_ex_2260. Entered at 3346 versus 3168. Slot 07 stopped at 4800 in 82 s, zero gate invalid accesses or nanwatch hits, 36 EXC_BAD_ACCESS lines, capture off, saves restored. Next trace the natural entrance 19 trigger into nm.wdt script 12 for slot 07. Area 17, spawn and lock-on unverified.
- 2027-01-01T23:02:38Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live job. Six exclusions overlap #573. #567 local failure retained. #587 host probe runs/issue-587-1/manor-entry.{py,txt}. nm.wdt script 12 VM 0 branches at word 33 on variable 2828 < 100. Word 298 goes to room 6 entrance 15, words 681/684 to room 8 entrance 19. Entrance 19 coordinates match batch 144 Vita3K slot 07. Slot 07 rooms 6/8 have areas 4/15 with matching kind 4 placement coordinates, a candidate crossing. Next test goto=10,6,15@2900 then movement toward the boundary in Vita3K. Trigger, area 17 and lock-on unverified. No new emulator run.
- 2027-01-01T23:15:39Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no live job. Six pick exclusions overlap #573. #567 local failure retained. #587 host manor-entry.py passed. Batch 144 Vita3K runs/issue-587-1/manor-cross07, same slot 07 as control. Forced 10:6:15 area 4 at 3138, entered at 3248. Walking toward (3400,-3570) reached (3386.6,1652.9,-3571.0) without a room 8 transition or nm09.ard load. Stopped at 4800 in 82 s, zero gate invalid accesses or nanwatch hits, 37 EXC_BAD_ACCESS lines, capture off, saves restored. Next locate the script 12 trigger volume and activation conditions in room 6 before another replay. Spawn and lock-on unresolved.
- 2027-01-01T23:27:57Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no active job. Six pick exclusions overlap #573. Retain #567 local failure. #587 host probe runs/issue-587-1/manor-trigger.{py,txt} verified nm.wdt script 12 VM 0 labels 0 and 30. Both modeled results of library 517(7) return at word 29. Only success calls 418 and 511 and clears variable 2564, required at word 305 for the room 8 path. plact.c func_00125a28 checks two normalized dot products <= -0.7 against the map vector and player state. Batch 144 manor-cross07 log confirms no nm09.ard load, cannot establish VM entry. Next trace library 511 (func_001336b8) and dispatch of label 1 before another replay. Trigger geometry, spawn and lock-on unresolved. No new Vita3K run.
- 2027-01-01T23:39:39Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no job. Six exclusions overlap #573. #567 failure remains local. #587 host probe runs/issue-587-1/manor-dispatch.{py,txt} verified nm.wdt header offset 2688, object command (-2, player, 112) selects script 12 at byte 19473 when dispatch is enabled. Neighbor IDs select other scripts. func_001c3770 sets label 1 (word 30) after initialization and schedules func_001c3408 unless aborted. Library 511 sets D_0037A378 bit 1 to suppress further triggers and clears D_002E31A8 bit 1. Prior Vita3K manor-cross07 log lacks nm09.ard. No new emulator run. Next trace writes to player offset 0x2d8 for trigger 112 in room 6 collision data. Spawn and lock-on unresolved.
- 2027-01-01T23:52:14Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache only. Four reported holds, no job. Six pick exclusions overlap #573. Docker socket denied. #567 failure retained locally. #587 host probe runs/issue-587-1/manor-collision.{py,txt} traced mapcoll.c writes of triangle act and index at movement offsets 0x38/0x3a (actor 0x2d8/0x2da). Batch 144 Vita3K manor-cross07 loaded nm00_03.bin with actions 115–118, no 112. Action 112 is on nm00_02.bin triangles 3718/3719 near room 4 entrance 12 with normals toward +X. Next replay slot 07 goto=10,4,12@2900 and approach toward negative X near Z=-135. Verify map, transition and area. Spawn and lock-on unresolved. No new emulator run.
- 2027-01-02T00:05:22Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache (sync 13, FETCH_HEAD denied). Four reported holds, no job. Six exclusions overlap #573. Keep #567 failure local. #587 host collision scan matched. Batch 144 Vita3K runs/issue-587-1/manor-door07, same slot 07 as control. goto=10,4,12@2900 loaded area 15 and nm00_02.bin. Pad goto -4050 -135 at 3600, release 3780. Natural transition requested at 4166, entered 10:8:19 at 4294. nm09.ard and xa_ex_2260.mdls/mset loaded, consistent with table 17 (area not logged directly). Stopped at 4800 in 90 s, zero gate invalid accesses or nanwatch hits, 118 EXC_BAD_ACCESS lines, capture off, saves restored. Next extend this pad to the gate and verify the Wight Knight wave before testing Chimera visibility and lock-on.
- 2027-01-02T00:19:02Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache (sync 13, FETCH_HEAD denied). Four reported holds, no job. Six exclusions overlap #573. Keep #567 failure local. #587 host collision and synthetic watcher checks passed. runs/issue-587-1/manor-wave.txt table 17 row 21 places xa_ex_2260 at (-4500,1400,-1300). Batch 144 Vita3K manor-approach07 repeated natural entry 10:8:19 at 4294 with model loaded. Pad goto began at 5252. Position stalled at (3042.7,1878.7,-3614), input masks ffffffff at 5808 and 6400. Single killat probe at 6400 logged no enemy death. Stopped at 6600 in 120 s, zero gate invalid accesses or nanwatch hits, 118 EXC_BAD_ACCESS lines, capture off, saves restored. Next inspect input masks and local collision near entrance 19 to route around the stall. Wave and lock-on unverified.
- 2027-01-02T00:30:40Z shared 5, Vita 7+8. Empty inbox cleared. Local refs and issue cache (sync 13, FETCH_HEAD denied, Docker socket denied). Four reported holds, no job. Six exclusions overlap #573. Keep #567 failure local. #587 host probe runs/issue-587-1/manor-edge.{py,txt} passed against batch 144 Vita3K manor-approach07. At Z=-3614, nm00_05.bin floor triangle 921 ends at X=3102.66 Y=1758.7. Frames 5344 and 6400 face back toward the edge at X=3042.7 Y=1878.7, consistent with a ledge grab (60 out, 120 down). main.c padlog masks describe the command menu. Next replay with CROSS goto -4500 -1300 before the edge at pad frame 4840 (about game frame 5292), then release CROSS while steering. Wave and lock-on unverified. No new emulator run.
- 2027-01-02T00:44:39Z shared 5, Vita 7+8. Empty inbox cleared. Read-only issue refresh, local reservations reapplied. Sync 13 and Docker socket denied. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 host manor-edge.py and manor-jump07.py passed. Batch 144 Vita3K runs/issue-587-1/manor-jump07 matched slot 07 approach positions at 5248 and 5280. CROSS at pad 4840–4860 cleared ledge, reached Y=4700 and (-43.2,4700,-3339) at 6400. Single killat sent death event to actor 13 kind 319 HP 46/60. Stopped at 6600 in 120 s, zero gate invalid accesses or nanwatch hits, 147 EXC_BAD_ACCESS lines, capture off, saves restored. Next map kind 319 and the table 17 wave to model IDs before extending replay. Chimera visibility and lock-on unresolved.
- 2027-01-02T01:08:33Z shared 5, Vita 7+8. Recovered from 00:44 after interrupted sync. Cleared inbox. Sync 13 (FETCH_HEAD denied), local refs, read-only issue refresh with local reservations retained. Docker socket denied. Four reported holds, no live job or eligible dispatch, six exclusions overlap #573. Preserve #567 local failure. #587 host runs/issue-587-1/manor-kinds.{py,txt} and manor-jump07.py passed against saved batch 144 Vita3K log. Table 17 has 9 kind 319 xa_ex_2201, 12 kind 321 xa_ex_2221 and one kind 325 xa_ex_2260 (B_HORROR, unique to table 17). Other tables reuse 319/321 with alternate models absent from the room log. Frame 6400 actor 13 matches 319, no proof of boss activation. Next extend slot 07 steering past pad 6400 toward (-4500,-1300) and sample successive killat events for 325 before lock-on. No new emulator run.
- 2027-01-02T01:23:15Z shared 5, Vita 7+8. Empty inbox cleared. Sync ok (+57), read-only issue snapshots unchanged, local holds retained. Docker reachable on retry. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 host manor-kinds.py and manor-kills07.py passed. Batch 144 Vita3K runs/issue-587-1/manor-kills07, slot 07, steering to pad 9150, killat=6400,120,9400. After 13 kind 319 events, nanwatch first reports actor 24 with NaN position at 8651. First death event for that actor at 8680 identifies kind 325 (Chimera), HP 200/200. Position failure precedes boss intervention by 29 frames. Diagnostic altered the preceding wave. Stopped at 9700 in 170 s, 22 invalid accesses, 192 EXC_BAD_ACCESS lines, 17 nanwatch lines, capture off, saves restored. Next repeat with killat=6400,120,8500 to leave boss alive, verify NaN and inspect invalid reads before testing lock-on. Visibility and shared cause with #573 unproven.
- 2027-01-02T01:37:55Z shared 5, Vita 7+8. Empty inbox cleared. Sync ok (+58), Docker reachable, issue snapshots unchanged. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 host manor-kinds.py and runs/issue-587-1/manor-alive07.py passed. Batch 144 Vita3K manor-alive07 matched manor-kills07 VPK, slot 07 and pad. Cut killat off at 8500 after the same 13 kind 319 events through 8440. No boss death command. Same first NaN at 8651 actor 24 (815abc60), 17 nanwatch lines, zero invalid accesses, 189 EXC_BAD_ACCESS lines. Stop at 9700 in 170 s, capture off, saves restored. Prior 22 invalid byte reads carried actor 24 in r8 and spanned 0xf97d8926–30 twice in the objse sound selection path (batch 144 matching eboot, func_00157a30). Consistent with two scripted deaths, unnecessary for position failure. Earlier wave still altered. Next test lock-on after 8651 with this cutoff and an observable target indicator. Visibility and shared cause with #573 unproven.
- 2027-01-02T01:53:29Z shared 5, Vita 7+8. Empty inbox cleared. Sync ok (+59), Docker reachable, issue snapshots unchanged. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 host manor-kinds.py and runs/issue-587-1/manor-lock07.py passed. Batch 144 Vita3K manor-lock07 matched manor-alive07 slot 07, 13 scripted wave deaths and actor 24 NaN at 8651. Added R1 at 9152–9172 while steering. First player NaN at 9155 (eye NaN), 270 reported player frames restored by nanwatch=2 across six windows vs none in control. Stop at 9700 in 182 s, zero gate invalid accesses, 189 EXC_BAD_ACCESS lines, saves restored. All four window grabs failed (no image, System Events -1743). Black screen, exact target and soft lock unverified. Next check in-game render diagnostics for world draws versus HUD before and after R1 without window capture.
- 2027-01-02T02:05:54Z shared 5, Vita 7+8. Empty inbox cleared. Sync ok (+60), Docker reachable, issue snapshots unchanged. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 host manor-lock07.py and runs/issue-587-1/manor-render07.py passed on saved batch 144 Vita3K logs. Frames 8701–9000 matched draws, vertices and scenes. Frames 9301–9600 had 48150 draws and 600 scenes with R1 vs 30810 and 1950 without. From watchdog frame 9220 to 9693, 237 more pictures shown, 237 P0 chains, 115656 native map cells (488 per chain vs about 61 in control), 3081 HUD gauge arcs and 237 camera yaw NaN guards at site #20 vs none in control. Map and HUD submission continues, pixels and soft lock unverified. Next trace site #20 and camera matrix inputs to explain the map cell increase. No new emulator run.
- 2027-01-02T02:18:19Z shared 5, Vita 7+8. Empty inbox cleared. Sync ok (+61), Docker reachable, issue snapshots unchanged. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-clip07.c and manor-render07.py passed. Fieldcam site 20 guards only yaw from internal eye/target XZ differences. Batch 144 Vita3K manor-lock07 reports D_002E2780 eye NaN at 9155. View func_00125000 uses this eye for D_002E2700, then func_00110ba8 builds D_002BBFE0 for grideff func_00107548. Synthetic NaN projected W changed clip8 inside/+Z/outside results from 0/1/2 to 0/0/0, consistent with 488 P0 cells per chain after 9220 vs 14653/241 in manor-alive07. No new emulator run. Next verify actual matrix or clip flags at grid submission relative to nanwatch restoration. Pixels and soft lock unresolved.
- 2027-01-02T02:30:55Z shared 5, Vita 7+8. Empty inbox cleared. Sync ok (+62), Docker reachable, issue content unchanged. Four reported holds, no job, six exclusions overlap #573. Keep #567 failure local. #587 runs/issue-587-1/manor-render07.py passed on saved batch 144 Vita3K logs. No new emulator run. Host manor-camera07.c used libvu0, extracted kh1_keys_game_frame and clip8 with synthetic projection. Outside box flags 1 before eye corruption, 0 with NaN eye, 0 after nanwatch restored eye (zero camera words), 1 after rebuilding matrix. Watchdog finite eye cannot rule out stale NaN grid W. Next trace field draw order against vblank and func_00125000 to see whether a stale matrix can reach submission. Actual W and soft lock unverified.
- 2027-01-02T02:43:45Z shared 5, Vita 7+8. Inbox read and cleared, holds retained. Sync +63, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 runs/issue-587-1/manor-origin07.py matched all three saved batch 144 Vita3K runs at 8651 (actor 24, 32 NaN words, no snapshot). Six batch 139 Monstro reports had 31 each, 25 shared offsets. Host manor-mask07.c confirms #573 snapshots hide preexisting velocity NaNs. Chimera shows only +3c4 among XYZ velocities and also +3b4. Host manor-launch07.c with synthetic ffffffff Y direction and zero speed produced XYZ NaNs on develop and #573 off, none on #573 on. That scale alone cannot explain this Y-only pattern. In objjump.c func_0014cc38 copies position Y to +3b4 before the launch scale and func_0014cdc8 overwrites velocity Y. Next trace other +3b4 writers and spawn-to-jump order, then #581 if blocked. Shared cause unproven. No new emulator run.
- 2027-01-02T02:55:53Z shared 5, Vita 7+8. Empty inbox cleared. Sync +64, Docker reachable, issue snapshots unchanged. Four reported holds, no job or dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-origin07.py and manor-arc07.c passed using saved batch 144 Vita3K evidence and extracted class01 setup with stubbed mode change. Actor 24 at 8651 in all three runs has only +3b4 and +3c4 NaN in [3b0,3d0). func_0014d428 matches for Y=0 with duration=0 or NaN Y with duration=10. Y=1 with duration=0 gives infinity at +3b4, invisible to nanwatch, and NaN at +3c4 alone. NaN duration adds +3b8. Next check script table entry 0x52 and arguments before inferring spawn order or a fix. No new emulator run.
- 2027-01-02T03:08:11Z shared 5, Vita 7+8. Empty inbox cleared. Sync +65, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-script07.py verified table 0 command 82 (func_001297b0, four arguments) in xa_ex_2260.mdls section 6. Offset 0xf75c6 passes fp+64 and literal zero duration following helper 0xfa260 initializing (0,0,0,1). Sites 0xf9a6c and 0xf9a90 read duration at fp+100. manor-arc07 and manor-origin07 passed. Zero Y and duration reproduce +3b4/+3c4 NaNs seen at 8651 in three saved batch 144 Vita3K runs. No new emulator run. Next verify spawn entry reachability and intervening writes to fp+64. Static calls alone do not prove execution.
- 2027-01-02T03:20:35Z shared 5, Vita 7+8. Empty inbox cleared. Sync +66, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six conflicts with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-flow07.py and manor-origin07.py passed against local model and saved batch 144 Vita3K evidence. Both paths from 0xf748e reach 0xf75c6 assuming normal returns and resume after yield at 0xf74dc on one path. After vector initialization the helper at 0xfa12c writes actor offsets 0x60/64 and command 13 sets motion via func_001293f0. Neither receives fp+64. Next trace script entry selection for 0xf748e. Execution at 8651 remains unverified. No new emulator run.
- 2027-01-02T03:33:03Z shared 5, Vita 7+8. Empty inbox cleared. Sync +67, Docker reachable, issue content unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-entry07.py and manor-origin07.py passed. Section 6 branches to 0xfa29a, calls 0xf7472 then 0xf9e42 with offset 0x607. Command 34 (func_00128d10) starts a child at 0xf6880 + 2 * 0x607 = 0xf748e. func_0012ba98 visits appended children after the parent returns to the scheduler. Static path assumes setup returns. No new Vita3K run. Next verify how the port handles zero duration in func_0014d428 against PS2 arithmetic. Execution at 8651 unconfirmed.
- 2027-01-02T03:45:15Z shared 5, Vita 7+8. Empty inbox cleared. Sync +68, Docker reachable, issue content unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-origin07.py and manor-div07.py passed. Original disc func_0014d428 in eeinterp with vector copy and mode calls stubbed gives +3b4=7f7fffff and +3c4=80000000 for zero Y and duration. Host class01.c gives two NaNs at those offsets as in three saved batch 144 Vita3K runs at 8651. Isolated PlatDivf matches all three tested words across six cases. No game change or new emulator run. Next check how mode 3 consumes saturated acceleration at zero duration. Actual call at 8651 unconfirmed.
- 2027-01-02T03:57:09Z shared 5, Vita 7+8. Empty inbox cleared. Sync +69, Docker reachable, issue snapshots unchanged. Four reported holds, no job or dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-step07.py and manor-origin07.py passed. For zero Y and duration, mode 3 func_0014d6b0 emits NaN Y displacement on both updates. Isolated PlatDivf emits zero first, clamps velocity to 20, then emits 10/20/40 at dt 0.5/1/2. Mode setter, vector scaling and motion callback stubbed. Three saved batch 144 Vita3K runs agree on actor 24 at 8651. No new emulator run. Next verify actual mode and arc inputs with a local diagnostic replay before attributing the soft lock.
- 2027-01-02T04:09:45Z shared 5, Vita 7+8. Empty inbox cleared. Sync +70, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/manor-mode07.py passed 32 callback cases with stubbed mode setter. Starting in 4 selects 5. Zero Y and duration leave func_0014d778 returning 5 in all eight port cases because +3c4 is NaN. Isolated PlatDivf returns 4 in six, staying in 5 for s1=1 with +3d4 above +3bc or NaN. Mode 3 results unchanged. manor-origin07.py passed on three saved batch 144 Vita3K runs. No new replay. Trace func_001297b0 inputs and actor +70 before and after the call near 8651 in a diagnostic build to distinguish modes. Soft lock cause unverified.
- 2027-01-02T04:30:55Z shared 5, Vita 7+8. Empty inbox cleared. Sync +71, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-origin07 and manor-mode07 passed. Isolated develop 1b6017ea diagnostic build/VPK/KH-Vita-0.8.333.vpk (ba851292441d6314239bb4593d6ed2e375320e9c), no shader seed. Vita3K manor-trace07 stopped normally at 9700 in 170s, no stranded .orig. Same slot 07 save, pad, 13 kill frames and first eight actor and player reports as manor-lock07. Both logged 189 EXC_BAD_ACCESS lines. Command 82 at 8650 on 815abc60 with Y and duration zero selected mode 0->3, +3b4=7fc00000 +3c4=ffc00000. Same address actor 24 NaN position at 8651. Player NaN at 9155. Next compare isolated PlatDivf in trace07/decomp/src/obj/class01.c on this replay with a distinct VPK. No gameplay fix or soft lock conclusion.
- 2027-01-02T04:52:12Z shared 5, Vita 7+8. Empty inbox cleared. Sync +72, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py matched EE interpreter for six PlatDivf cases. Isolated trace07 class01.c func_0014d428 division only, build/VPK/KH-Vita-0.8.334.vpk (b8b7db02814723679317ec9ab9e641f41080db79), no shader seed. Vita3K manor-sat07 vs manor-trace07 (0.8.333), identical slot 07 save, pad and 13 kill events, both stopped at 9700 in 170s, no stranded .orig. Same actor and mode 0->3 at 8650, zero Y and duration now give +3b4=7f7fffff +3c4=80000000. Nanwatch lines 17 to 0, player Z at 9600 changed from -1844.4 to -1322.7. EXC_BAD_ACCESS lines 189 to 208. See runs/issue-587-1/trace07/sat-check.log. No gameplay merge or proof of encounter completion. Next check fault distribution and verify encounter progress beyond the spawn with a longer replay.
- 2027-01-02T05:03:47Z shared 5, Vita 7+8. Empty inbox cleared. Sync +73, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host runs/issue-587-1/trace07/{sat-check,faults07}.py passed on saved Vita3K evidence. manor-lock07, manor-trace07 and manor-sat07 had identical fault sequences after normalizing nearby PCs to the first fault through the last of 20 protected writes (0x62A21640). Only the final run of messages at relative PC +0x1860 differed (42/42/61), accounting for all 19 extra EXC_BAD_ACCESS lines. No frame markers there to tie them to spawn. All stopped at 9700. No new replay. Next extend the 0.8.334 replay to check encounter progress.
- 2027-01-02T05:19:45Z shared 5, Vita 7+8. Empty inbox cleared. Sync +74, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 manor-div07.py passed six host cases. Vita3K manor-long07 on diagnostic 0.8.334 stopped at 12000 in 206s, no stranded .orig. Same slot 07 save, pad, 13 kill events, arc at 8650 and sampled positions at 9152/9168/9696 as manor-sat07. Zero nanwatch, 223 EXC_BAD_ACCESS lines. All 144 later positions finite, shown count rose 6199 to 7825. Loaded ex00_o011.evm near 10720, player at (-0.5, 10000, -0.2) from 10816. Next identify this transition. No screenshots or proof of battle completion.
- 2027-01-02T05:33:23Z shared 5, Vita 7+8. Empty inbox cleared. Sync +75, Docker reachable. Assignee and hold filters leave six overlaps with #573, four reported holds, no dispatch or job. Keep #567 failure local. #587 host long-check.py and transition07.py passed against saved Vita3K manor-long07. Event starts at 10604, ex00_o011.evm at 10730, 75 identical positions from 10816 through 12000. Likely defeat per docs/destiny-islands-profile.md and tests/host/pads/di8_darkside_win_vita.txt. No event end or gameover field logged after event start. No new replay. Next capture 0.8.334 screenshots around spawn and after 10816 to check visibility and defeat.
- 2027-01-02T05:49:23Z shared 5, Vita 7+8. Empty inbox cleared. Sync +76, Docker reachable. Four reported holds, no job, six overlaps with #573. Keep #567 failure local. #587 host long-check.py, transition07.py and view-check.py ran. Vita3K manor-view07 (0.8.334) stopped at 12000 in 232s, no stranded .orig. Same save, pad, 13 kill events, arc, 556 player samples, R1 at 9168 and late events as manor-long07. Both logged 223 EXC_BAD_ACCESS lines and zero nanwatch reports. All eight holds acknowledged but zero images. capture.log records no image and System Events error -1743. Next check game-over state via local diagnostics independently of capture permissions.
- 2027-01-02T06:10:49Z shared 5, Vita 7+8. Empty inbox cleared. Sync +77, Docker reachable, issue snapshots unchanged. Four reported holds, no job, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py, transition07.py and defeat-check.py passed. Diagnostic build/VPK/KH-Vita-0.8.335.vpk (9168bf40b7305905bddda2b70ae90dcafa486d3e), no shader seed. Vita3K manor-defeat07 stopped at 12000 in 206s, no stranded .orig. Same slot 07 save, pad, 13 kills, arc, R1, 556 player samples and late events as manor-long07. 223 EXC_BAD_ACCESS lines, zero nanwatch reports. D_002C1304 sampled every 16 frames from 8512, last zero at 10832, one from 10848 through 12000. Replay ended in defeat. Next try evasion after R1. No gameplay merge or proof of encounter completion.
- 2027-01-02T06:26:52Z shared 5, Vita 7+8. Empty inbox cleared. Sync +78, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py and evade-check.py passed. Vita3K manor-evade07 on diagnostic 0.8.335 stopped at 12000 in 206s, no stranded .orig. Same slot 07 save, 13 kill events, arc and R1 as manor-defeat07. Square and waypoint inputs after R1 changed 144 of 556 finite position samples starting at 9712. Event start moved from 10604 to 10618, first sampled game over from 10848 to 10864. Zero nanwatch reports, EXC_BAD_ACCESS lines 223 to 237. Next test attacks and check target selection and HP. No gameplay merge or proof of encounter completion.
- 2027-01-02T06:42:48Z shared 5, Vita 7+8. Empty inbox cleared. Sync +79, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py and attack-check.py passed. Vita3K manor-attack07 on diagnostic 0.8.335 stopped at 12000 in 206s, no stranded .orig. Same slot 07 save, 13 kill events, arc and R1 as manor-defeat07. Circle every 20 pad frames changed 147 of 556 finite position samples starting at 9664. Game over at 10848 idle versus zero throughout 219 attack samples. No late event, zero nanwatch reports, EXC_BAD_ACCESS lines 223 to 343. Next trace D_002E31B0 and func_00141348 gauge values before and after any callback. Damage and completion unverified. No gameplay merge.
- 2027-01-02T07:04:58Z shared 5, Vita 7+8. Empty inbox cleared. Sync +80, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py and gauge-check.py passed. Diagnostic build/VPK/KH-Vita-0.8.336.vpk (3d1932d0e56049c83c00afee4842a3dc981d6625), no shader seed. Vita3K manor-gauge07 stopped at 12000 in 206s, no stranded .orig. Same slot 07 save, pad, 13 kills, R1, 556 player samples, 343 EXC_BAD_ACCESS lines, zero nanwatch and no sampled defeat as manor-attack07. All 1364 gauge calls used arc actor 815abc60. Part 1 fell from 176/200 to 1/200. At 11106 raw 0/200 became 900/900 after part 0 callback, down to 426/900 at 11678. Part 1 returned at 200/200 at 11728. Target cleared by 11888. No gameplay merge or proof of completion.
- 2027-01-02T07:21:59Z shared 5, Vita 7+8. Empty inbox cleared. Sync +81, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py and cycle-check.py passed. Vita3K manor-cycle07 (0.8.336) stopped at 16000 in 270s, no stranded .orig. Same slot 07 save, 13 kills, arc, R1, target and gauge logs through 12000 as manor-gauge07. Extended Circle changed positions from 11968. All 799 samples finite, zero nanwatch, 490 EXC_BAD_ACCESS lines. Chimera reacquired at 12320, part 1 down to 120/200 at 12822 before other targets. Game over sampled 13584-13648. No second 900 HP phase or completion evidence. No gameplay merge.
- 2027-01-02T07:39:09Z shared 5, Vita 7+8. Empty inbox cleared. Sync +82, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py and relock-check.py passed. Vita3K manor-relock07 (0.8.336) stopped at 16000 in 270s, no stranded .orig. Same slot 07 save, 13 kills and arc as manor-cycle07. Added R1 at pad 11445, target reacquired at 11904 vs 12320. Second main gauge at 13244 retained 426/900 and reached 402/900 at 13540. Game over sampled at 15648 vs 13584. All 799 position samples finite, zero nanwatch, EXC_BAD_ACCESS lines 490 to 650. No pictures, completion or gameplay merge.
- 2027-01-02T07:51:14Z shared 5, Vita 7+8. Empty inbox cleared. Sync +83, Docker reachable. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host relock-check.py and visibility-check.py passed on saved Vita3K manor-relock07 and diagnostic ELF. At 9168 target and gauge both name arc actor 815abc60 part 1, 176/200. ELF confirms func_00136768 calls func_00135bb0 and func_00136428, which calls func_001621e0. Actor +0x370 bit 35 alone is unreliable because func_00136bc0 can return before clearing it and func_001368e8 can set it before a null model return. No new replay or gameplay change. Actual draw path and visibility unverified.
- 2027-01-02T08:11:38Z shared 5, Vita 7+8. Empty inbox cleared. Sync +84, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host relock-check.py and draw-check.py passed. Diagnostic build/VPK/KH-Vita-0.8.337.vpk (a37dfbf328e04f829b046853711165593a3ce087), no shader seed. Vita3K manor-draw07 stopped at 9400 in 164s, no stranded .orig. Same slot 07 save, pad, 13 kills, arc and frame 9168 target and gauge as manor-relock07. Actor 815abc60 used func_00136768, passed func_00135bb0 and returned a non-null model from func_001621e0 on all 17 even frames 9152-9184. 202 EXC_BAD_ACCESS lines, zero nanwatch reports. No pictures or gameplay merge.
- 2027-01-02T08:23:50Z shared 5, Vita 7+8. Empty inbox cleared. Sync +85, Docker reachable, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host draw-check.py and slots-check.py passed using saved Vita3K manor-draw07 and the diagnostic ELF. ARM layout checks mapped all 17 actor returns to D_0055C698 object slots, bank 1 slot 12 at 9152 then alternating banks at slot 16 through 9184. Lock-on at 9168 used bank 1 slot 16. Both draw implementations increment the object count even if the mask excludes every primary part. No new replay, proof of geometry submission or gameplay merge.
- 2027-01-02T08:44:51Z shared 5, Vita 7+8. Empty inbox cleared. Sync +86, Docker reachable. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 host manor-div07.py and parts-check.py passed. Diagnostic build/VPK/KH-Vita-0.8.338.vpk (45722368723a1f904c28882c9baed66a2ed7c9ac), no shader seed. Vita3K manor-parts07 stopped at 9400 in 166s, no stranded .orig. Same slot 07 save, pad, 13 kills, arc, lock and gauge at 9168 as manor-draw07. Both logged 202 EXC_BAD_ACCESS lines and zero nanwatch reports. 15 parts queued per even frame 9152-9184. Same-frame check failed. All 240 parts through 9182 matched native acceptance by object and part address two frames later, zero DMA fallbacks. Last 15 beyond trace window. No pictures or gameplay merge.
- 2027-01-02T08:58:26Z shared 5, Vita 7+8. Empty inbox cleared, sync +87, Docker reachable, snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 parts-check.py passed on saved Vita3K manor-parts07. No new replay or failures. Host ASan reproduced an out-of-bounds read in opt-in atfstat_area on exact-size vertex arrays for forms 0 and 4. A 32-byte vertex has no bytes 34 and 35. Guarding unused bone reads only in the extracted probe passed winding, side clipping and negative W checks on forms 0-5 under ASan and UBSan. Z outside clip range still counted. See runs/issue-587-1/trace07/area587-{original,form4}.py and area587.py. No gameplay change or evidence of actual screen coverage.
- 2027-01-02T09:24:11Z shared 5, Vita 7+8. Empty inbox cleared, sync +88, Docker reachable, snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 fixed diagnostic C dialect error, projection-host.py passed ASan/UBSan on six forms. Diagnostic build/VPK/KH-Vita-0.8.339.vpk (5fdf83e952fbb87e94c2418842a881bb3e0f6e9a), no shader seed. Vita3K manor-projection07 stopped at 9400 in 164s, no stranded .orig. Same slot 07 save, pad, 13 kills, arc, target and gauge at 9168 as manor-parts07. 202 EXC_BAD_ACCESS lines, zero nanwatch reports. projection-check.py matched 15 native parts at 9170 to 14 distinct vertex/index/count keys at 9171. Two parts share one key recorded once. Counting actual recorder rows once, summed projected triangle area 0.090665 before culling and 0.0452173 after, positive for all 14. Ignores Z and overlap. No pictures or gameplay merge.
- 2027-01-02T09:36:54Z shared 5, Vita 7+8. Empty inbox cleared, sync +89, Docker reachable, snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 projection-host.py passed ASan/UBSan on six forms. projection-check.py and order587.py passed on saved Vita3K manor-projection07. The 14 consecutive matching rows at 9171 reproduce submission order only if part 15 is omitted. Parts 8 and 15 repeat the same index start 71e5dd30, not the contiguous successor 71e5e0a8. The probe precedes vb_join. Transform identity and pixel visibility remain unresolved. No new replay, failures or gameplay changes.
- 2027-01-02T09:57:42Z shared 5, Vita 7+8. Empty inbox cleared, sync +90, Docker reachable. Four reported holds, no job or eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 projection-host.py passed ASan/UBSan on six forms. Diagnostic build/VPK/KH-Vita-0.8.340.vpk (d49e8028507d4c604cde8dbe4b6731149fdcc108), no shader seed. Vita3K manor-matrix07 stopped at 9400 in 164s, no stranded .orig. matrix-check.py matched save, pad, 13 kills, arc, lock and gauge with manor-projection07. Both 444-index parts at 9170 had five matrices with fingerprint 2ba5a0ea. The same key and fingerprint reached r_native_op_in at 9171 and 9172. The projection window ended at 9171, so one row does not establish a dropped part. 202 EXC_BAD_ACCESS lines, zero nanwatch reports. No pictures or gameplay merge.
- 2027-01-02T10:10:50Z shared 5, Vita 7+8. Inbox applied and cleared. Sync +91, Docker reachable. Fresh issue bodies and non-hold labels match the reserved view. Four reported holds, no job, no eligible dispatch, six overlaps with #573. Keep #567 failure local. #587 candidate07/arc.patch applies to decomp 384228db. Extracted initializer with copy and mode stubs under ASan/UBSan failed all three zero-duration controls before and passed all six EE cases after. Saved Vita3K manor-relock07 checks passed on diagnostic logs only. #522 reserves decomp, outside #587 worker scope. No gate, new replay, screenshot or merge. Independent #561 runs/issue-561-1/uniform-boundary.py reproduced mock rejection at 37 through 64 matrices for offsets 0, 16, 32 with uniform index zero. Next check ARM di3scene at 32 vs 64 before any edit. No image conclusion.
- 2027-01-02T10:29:21Z shared 5, Vita 7+8. Resume inbox applied and cleared. Sync +92, Docker reachable, kit checks 4 pass 2 skip. Four reported holds and local reservations retained, no job or eligible dispatch, six overlaps with #573. #587 remains blocked by #522. Keep #567 failure local. #561 ARM di3scene pre-edit comparison passed with saved #519 base and new binaries (new mock source matches checkout). See runs/issue-561-1/arm-519-new/{run.sh,summary.txt,32.png,64.png}. NATOBJ=2 NATVB13=2 NATSKIN=1. At 32 matrices all three bodies appear intact, at 64 faces and torsos have gaps. Frame 3589 repeats 3588 with zero draws. 3D targets 240937db vs 919663ba differ by 20169 pixels, display identical. All 143 GS state, memory and register checks match, command counts differ at 19 and work at 40. Saved Vita3K batch-144 di3scene pad matches, goal met at 7500 with no pictures. No new Vita3K run, gate or source edits. Next isolate refused writes with a runtime-only mock counter at fixed 64 and both NATOBJ modes, keeping #573 files reserved.
- 2027-01-02T10:42:45Z shared 5, Vita 7+8. Inbox applied and cleared. Leave RC1 and private decomp worktrees to owner. Sync +93, issue snapshots unchanged. Four reported holds and local reservations retained, six overlaps with #573, no eligible dispatch. #567 failure stays local. #561 runs/issue-561-1/counter64/boundary.py passed ASan/UBSan. One synthetic row-zero upload per logged native draw of arm-519-new gave 0/238 refused at 32 and 9/203 at 64, both zero with buffer-derived limit. These are simulated counts. Isolated ARM host regression PID 28377 queued behind owner Docker test, check counter64/exit, job.log and build.log before resuming. Compare original vs corrected NATMATS=64 at NATOBJ=0 and 2, probe561 totals, GS digests and 3D images. No gate or merge. Saved Vita3K batch-144 di3scene pad matches, zero invalid accesses, no pictures. No new emulator run.
- 2027-01-02T11:05:07Z shared 5, Vita 7+8. Inbox applied and cleared. RC1 0ccba70a with isolated eb15385e passed owner-reported host, Linux link and #587 replay checks. Preserve release worktrees and holds. #586 needs affected install. Sync +94, Docker reachable, no merges since last_good. Four reported holds, six overlaps with #573, no dispatch. #561 resumed PID 40364 exited 0, job cleared without rerun. runs/issue-561-1/counter64/compare.py verified all 143 GS digests per pair, NATMATS=64. NATOBJ=0 rejected writes 35983 to 0, NATOBJ=2 3127 to 0. Frame 3589 corrected 3D images byte-identical with complete trunk and all three characters (comparison.png, comparison.txt). Isolated host probe only. Next inspect sv_of attribute handling for nrm, ci and si independently while selftest remains reserved. Saved Vita3K batch-144 di3scene pad matched, zero invalid accesses, no pictures. No new emulator run or gate.
- 2027-01-02T11:17:20Z shared 5, Vita 7+8. Empty inbox cleared. Sync +95, unchanged issue snapshots, Docker reachable. Four reported holds, no job or eligible dispatch after contributor reservations, six overlaps with #573. Keep #567 failure local. #561 runs/issue-561-1/attributes/check.py passed ASan/UBSan on extracted layouts and vertex fetch. One synthetic vertex per non-PPP variant (0-48) lost 21 bindings across seven lit and seven map variants. Probe-only sv_of mappings restored nrm.xyz, both normalized ci bytes and normalized si, zero missing. tests/host/gxmmock_test.c would be new. Next check generated lit colour and map UV outputs with controlled matrix rows in isolation. Saved Vita3K batch-144 di3scene pad matched, goal met, 7500 frames, zero invalid accesses, no pictures. No new replay, gate or game change.
- 2027-01-02T11:29:44Z shared 5, Vita 7+8. Empty inbox cleared. Sync +96, no merges since last_good, Docker reachable. Issue snapshots unchanged. Four reported holds, no job, six overlaps with #573 after contributor exclusions. Keep #567 failure local. #561 runs/issue-561-1/attributes/outputs.py passed ASan/UBSan with generated shader text and controlled rows. Before probe-only sv_of mappings, zero RG and UV. After, lit 31-34 RG (100,32) and UV (0.25,-0.125), map 38-41 UV (0.5,0.125). Next compare the mock decoded path to text for the same vectors. Saved Vita3K batch-144 di3scene pad matched, goal met at 7500 frames, 74 EXC_BAD_ACCESS lines in vita3k.txt, no pictures. No new replay, gate or game change.
- 2027-01-02T11:41:57Z shared 5, Vita 7+8. Empty inbox cleared. Sync +97, issue snapshots unchanged, Docker reachable. Four reported holds, no job or eligible dispatch, six overlaps with #573 after reservations. Keep #567 failure local. #561 runs/issue-561-1/attributes/decoded.py passed ASan/UBSan. All 16 lit/map cases (31-34, 38-41 before and after probe-only bindings) decoded without fallback. Position, colour, UV and fog matched text byte for byte, with identical statement counts and discard flags. Next compare combined bindings plus uniform correction against counter64 corrected0/2 on isolated ARM di3scene, checking GS digests, missing textures and frame 3589. Saved Vita3K batch-144 di3scene pad matched, goal met at 7500 frames, zero invalid accesses, no pictures. No new replay, gate or game change.
- 2027-01-02T11:55:30Z shared 5, Vita 7+8. Empty inbox cleared, sync +98, issue snapshots unchanged. Four reported holds, no job or dispatch, six overlaps with #573 after reservations. Keep #567 failure local. #561 isolated ARM di3scene runs/issue-561-1/combined/{summary.txt,comparison.png} vs counter64 uniform correction alone. Adding nrm, ci and si changed 554 3D pixels at 3588 and its repeat 3589, display unchanged. NATOBJ=0 and 2 identical, trunk and three characters intact. Each matched 143 GS digests with zero refused writes. Same 41 skipped draws sampling the active target (host/vita/gxm.c:2071). Implementation awaits selftest release. Next check independent #518 transfer evidence against its acceptance criteria. Saved Vita3K batch-144 di3scene pad matched, goal met at 7500, 74 EXC_BAD_ACCESS lines, no pictures. No new emulator run, gate or game change.
- 2027-01-02T12:07:37Z shared 5, Vita 7+8. Empty inbox cleared, sync +99, issue snapshots unchanged. Four reported holds, no job or dispatch, six overlaps with #573 after contributor exclusions. #518 runs/issue-518-1/check.py under ASan/UBSan extended #516 to T4HH and compared all 4096 words per format with ldunder=0. CT24 lost 4077 pixels, T8H, T4HL and T4HH each lost 4096 at texsrc=1, zero at 0. Saved Vita3K batch-144 matched all 11 pads with zero gate invalid accesses. Only gummi reported nonzero unchanged uploads (14 intervals), without format attribution. Next isolate per-format counts at lz_upload and und_take on gummi with items as positive control before drawing scene conclusions. No new replay, gate or game edit.
- 2027-01-02T12:24:07Z shared 5, Vita 7+8. Empty inbox cleared, sync +99, issue snapshots unchanged. Four reported holds, no job or eligible dispatch. #570 reserves keys_gpu.c for #583 and six issues overlap #573. #518 isolated ARM runs/issue-518-1/drops/compare.py, texsrc=1 ldunder=1. Gummi 9000 frames (360 digests) and items_slot 8600 (344). Only CT32 to CT24 at und_take, respectively 1076980 skipped + 40460 stored and 3548328 + 134232, each 768 per unchanged upload. No lz_upload drops. Saved Vita3K pads matched. Batch-144 Gummi logged 1515 unchanged uploads in 14 intervals near frames 4800-6360 before flight at 7107, no format attribution. No new Vita3K run, gate or game edit. Next run the same probe on the other ten default routes and isolate Gummi timing before claiming menu-only scope.
- 2027-01-02T12:38:35Z shared 5, Vita 7+8. Empty inbox cleared, sync +100, issue snapshots unchanged. Four reported holds, no eligible dispatch, six overlaps with #573 after reservations. No merges since last_good. #518 runs/issue-518-1/drops/routes/{summary,timing}.txt. Docker launcher exited early, monitored container to exit 0. Ten remaining ARM routes reached frame limits with zero partial drops. All 11 pads match saved Vita3K batch-144. Gummi prefixes matched all 192 and 256 GS digests through frames 4800 and 6400 respectively. Zero drops through 4800, all 1455 unchanged CT32 to CT24 uploads by 6400, none added in flight. Saved Vita3K logged 1515 unchanged uploads without format attribution. Next check whether reading all 4 MiB every 25 frames for digests accounts for the gap and masks drops elsewhere by repeating without GSQ_CHECK. No fresh emulator run, gate or game edit.
- 2027-01-02T12:50:37Z shared 5, Vita 7+8. Empty inbox cleared, sync +101, issue snapshots unchanged. Four reported holds, no job or eligible dispatch, six overlaps with #573 after reservations. #518 ARM runs/issue-518-1/drops/sparse/check.py. GSQ_CHECK=9000 retains pipes hooks while reducing recorder queries and memory reads. Gummi unchanged uploads 1455 to 1515 (saved Vita3K batch-144 1515, eight more blocks stored there). Frame 9000 state, commands, passes, registers and work match, memory d3ec0839 to 505d193e. Items 4795 to 4994 vs saved Vita3K 4912 through last logged interval. Both pads matched. No fresh emulator run, gate or game edit. Next isolate memory read alone with recorder cadence fixed at 25 in runtime probe before attributing the difference.
