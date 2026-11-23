# The Gummi Warp Hole flight: where the game thread's time goes (#277)

2026-11-23, branch `auto/277-1`. Profiling only: no source changes.

## The problem

The console runs of 0.8.261 (`runtime/hw-0.8.261/RESULTS.md` in the main checkout; logs `runtime/hw-0.8.261/gummi/kh1.log`
and `gummi-hand0/kh1.log`) fly the `gummi` route's Warp Hole at **20.2 pictures/s** over frames 6,500-9,000. The worst
windows are at 13/s. `hw_log.py windows` puts the game thread at 93-97 % of core 0 for the whole flight. The GPU thread
is at 62-72 % and the GS worker at 44-52 %, so the game thread is the limit. #198 (`gummore`), #207, #241 and #249
(`gumhand`) did not move the console: `gumhand=0` gives 20.2 either way, and `gummore=3` and `0` give 19.1 each
(0.8.248, `runtime/hw-pr255/gummi-g3`, `gummi-g0`).

For 30 pictures/s the game thread must drop about a third: from ~49.5 ms a picture to ~33.3 ms, or **~620 ms of its
~1,900 ms in a 2 s window** at today's picture count.

(DRAFT: the sections below are filled in as the profile lands.)
