# Destiny Islands room 3: the day's-end cutscene played whole (#217)

2026-11-19, branch `auto/217-1`. The owner's Vita runs of build 0.8.226 (`runtime/hw-manual-20261119-di/kh1.log` and
`.../hw-manual-20261119-di2/kh1.log` in the main checkout) play the first day's end event in world 1 room 3
(entrance 10, the islet at sunset; `di04_n041` / `n043` / `n042.evm`, voices `di_009`-`di_012`, then Disney Castle) at
a median of 46.5 pictures a 2 s window (23/s). The limit is the game thread on core 0: 1.87-1.93 s of CPU in every
2 s window. In the window at frame 5,466 of the first log the game thread's time is 1,245 ms of "the rest (the game's
code)" and 758 ms of DMA walks, 401 ms of them renderer B's mesh (`walk by kind: B mesh 401 / 261`). The frame's
commands (801 ms) are on the GPU thread (core 2) and the GS worker on core 1; neither is waited for.

This is not #180's skip run (`docs/di-room3-game-stall.md`): here the event plays, nobody presses START, and its
effects step normally (`ppp.steps` ~1 a frame).

## Stage 1: the route and the benchmark scene

`tests/host/pads/di3_scene_vita.txt` is `di3_skip_vita.txt` without its START: the card's newest save loaded,
`goto=1,3,10` asks for the room as its door does, the event starts at once and, with no input, plays to Disney
Castle. `skipscenes=1` stays in the config as on the other goto routes; only START skips, and the script never
presses it (the owner's runs had `skipscenes=1` too).

`autopilot/config.json`:

- route `di3scene`: the pad above, `goto=1,3,10`, `mc=ux0:data/kh1/mc-autopilot`, `skipscenes=1`, `cdasync=0`,
  `snd=0`, `frames=7500`, timeout 900 s;
- benchmark scene `di3-day-end-cutscene`: frames 3,300-7,200 (13 perfcount windows, all inside the event).

Vita3K run (VPK `autopilot-95189ff7`, `$RUNS/auto-217-1/di3scene/kh1.log`, exit 0, 140 s): room 3 at 2,838, `kh1-skip:
frame 2850: event starts`, `di04_n041.evm` and `di04_n043.evm` loaded, voices `di_009` to `di_011`, stop at 7,500 still
in the event (the host reaches Disney Castle at ~10,900, past the route's end). Per frame over 3,300-7,200
(`perf_report.py`): 116 draws, 34,692 vertices, 548 VU1 runs (513 native), 15.6 VU1 kicks, 1.2 PPP steps, 95 PPP
particles. The counters swing by window as the event's shots change (28,114-54,847 draws a window).
