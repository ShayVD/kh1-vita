# Where the loop stopped, and how to go on (2026-12-29, 18:50 UTC)

The owner: "wrap up work right now and leave it ready to pick up another time". Nothing runs, nothing is queued, no lock is
held. Every step is in `state.md` (the JSON block and its last notes); this page is the short way in.

**To go on**, open a session in this folder and type:

```
/loop encore-playbooks:port-autopilot — resume phase 7 (native) with phase 8 as the second lane, from the repo's autopilot state; testing on Vita3K only
```

Paths below are relative to `runtime/autopilot/` unless they start with `../` (beside this checkout). `runtime/` is not in Git: it
is on the owner's Mac only.

## Finished

- **develop holds batch 141, version 0.8.329** (`build/VPK/KH-Vita-0.8.329-batch141.vpk`, SHA-1 8c7bb7f5): the first Darkside and
  the music after a skipped scene (#565, #562), faster room loads (#547), fewer draws in Atlantica (#548), the page on the final
  boss's slow seconds (#334). Its 11 emulator routes and the whole Linux set passed. **It has not run on a Vita.**
- **The Vita has 0.8.328 and is free.** All runs are read: `runtime/hw-0.8.328/RESULTS.md`.
- **The missing arms and legs (#569)** are shown and cured in a case that happens by itself (`docs/missing-limbs.md`).
- **The approved replies are all posted** (#569, #565, #562, #414; #383 closed). The players' tickets stay open until the next public release
  or their answer; no reply is owed.

## Half done

The helpers' runs ended early; nothing is lost. No branch here is pushed, none has an uncommitted change, and all merge with
develop as it is now. Merge develop into each one first.

| Ticket | Where | Done | Left |
| --- | --- | --- | --- |
| #522 with #340, two tables one entry short | `../kh1-vita-issue-522` (c3c28f01) and `../kh1-decomp-522` (186ebed9) | code, tests, `reports/522-1.md` | step 1 |
| #567, big characters' shadows cut off | `../kh1-vita-issue-567` (6d388a7a) | code, tests, documents, `reports/567-1.md` | step 2 |
| #573 with #575, enemies placed at "not a number" | `../kh1-vita-issue-573` (12209cad, WIP) | the fix's first half; it compiles, no test yet | step 3 |
| #494, talk scenes stop for 0.2 to 0.7 s | `../kh1-vita-issue-494` (empty branch) | the order, `wf/brief-494.md` | step 4 |

### In this order

1. **#522 with #340.** The container job never got its turn (the PS2 build and the 32-bit tests, up to 2 hours):

   ```bash
   . runtime/autopilot/env.sh; J=$RUNS/issue-522-1/job; ENCORE_DQ_LABEL="kh1-vita: kh1-decomp matching build" python3 -I third_party/encore-docker/tools/docker/queue.py bash $J/queue_job.sh > $J/queue.log 2>&1; echo $? > $J/queue.rc
   ```

   Then fill the report's `@STATUS@`, `@JOB@`, `@PORT32@` and `@SHIFT@`, and have it reviewed. If the PS2 build is byte-identical,
   the two commits go to kh1-decomp's `main` as a fast-forward (the owner: "Yes, straight to main"; the port's pointer names
   186ebed9, so no squash and no rebase). Then the port branch's gate. `runs/issue-522-1/port_selftest.patch` goes into the batch.
2. **#567.** Its container job never got its turn either:

   ```bash
   . runtime/autopilot/env.sh; cd ../kh1-vita-issue-567 && testlock 'bash tests/host/linux_selftest.sh -- bash build/w567/ct.sh' > $RUNS/issue-567-1/linux.log 2>&1; echo $? > $RUNS/issue-567-1/linux.rc
   ```

   Then fill `CONTAINER-RESULT` and `CONTAINER-PATCH` in the report, a review, the gate. `runs/issue-567-1/port_selftest.patch` goes
   into the batch.
3. **#573 with #575.** Go on from the WIP commit with `wf/brief-573-575.md`; the drafts of the tests and of #575's half are in
   `runs/issue-573-1/scout/give575/`.
4. **#494.** Start it with `wf/brief-494.md` (`wf/wave141.js`, args `[{"n":494}]`) and an entry in `workers[]`. It needs a row in
   `host/ovr/overrides.tsv`, so the batch makes the full build.
5. **#583 (Monstro's Chambers) and #558 (Atlantica's lost texture)** need their orders first: `wf/kh1-scout.js` with
   `wf/kh1-scout.args.json`.
6. **Then:** #577 (after #567), #582 (after both), #553, #554, #561, #570, #566; the rest as `pick` gives it.

Before the next batch builds: copy `../kh1-vita-batch/build/work` to `base-141/work`, the new relink base (`base-140` is one batch
old and still works).

## Waits for the owner

- **A new word for the Vita.** 0.8.329's install and its checks are ready: `perf_candidates[]` with status `queued` (#547, #548, #565,
  #334; older: #460, #512). #260, #453, #503, #528 and #529 also need the console.
- **The next public release:** "No plan yet" (2026-12-29). A pull request from develop into main: none open, none asked for.
- **Six finished work folders** may be deleted (merged, nothing uncommitted, about 17 GB): `../kh1-vita-issue-` 334, 535, 547, 548, 565
  and 569.

## Keep off

- #542 (a player works on it), the tickets assigned to ggdrn (#121 to #124, #126, #127, #326, #380), other players' tickets beyond the
  approved replies.
- `../kh1-vita-hotfix` (uncommitted changes), `../kh1-vita-issue-464`, `.claude/worktrees/`, `runtime/release-next/`.

## Tools and lessons kept

- `helpers/`: the scripts for pictures, counters and transcripts that had lived in a temporary folder only.
- `retro-next.md`: what the next retro should carry over to Encore, with the evidence.
