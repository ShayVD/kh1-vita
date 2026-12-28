# A start that hangs on a black screen after the sound bank (#514)

One of 134 logged console runs (0.8.312, `runtime/hw-0.8.312/dj-keep0/kh1.log`) never left start-up: the log stops at
`loaded amusic/se000.dat`, no picture is shown, the game thread only waits for vblanks, and the sound goes on ticking.

## What the game waits for

`gamestate.nostrict.c` loads `se000.dat` (`func_0011cb80`), hands it to the sound driver (`func_0011cd20`,
`src/sound/sndctl.c`) and then loads `allarea.nam` (`func_0010fc98`). The hand-over is:

    func_001ed220(...);            /* D_0063F540 += 1, command 4 queued */
    func_001ed658(...);            /* D_0063F540 += 1, command 3 queued */
    func_001edba0();               /* the queue sent (RPC 30) */
    while (!func_001ecfd8()) func_001104e0();   /* while D_0063F540 is ZERO: a vblank */

`D_0063F540` is the status block's word at +0x1F00, the bank transfers not yet done. Every other reader waits for it to
be 0; this loop waits for it to be **non-zero**. The EE adds one a transfer and the driver writes its own count over it.

## How the answer is lost

On the Vita the driver runs on the tick thread (`host/port/snd.c`): RPC 30 is copied into a FIFO, the next tick runs it.
A transfer takes no time there. Through the real driver, the first tick after the send writes 2 and the second writes 0.
Two ticks can run back to back, since the tick thread works up to 8 ticks ahead of the mixer, and it is above the game
thread in priority and may run on its core.

If two ticks run between the send and the game's first look, the count is already 0. Nothing raises it again, so the loop
never ends. The game thread clears its 32 KiB queue between the two, which is the window.

The driver's work was done: the log's `sound transfers left 0` is the lost answer, not a sign of health.

The disc read (`cdasync`) is not involved: `se000.dat` was loaded and logged before the hand-over, and
`cd_busy` is set before the request's signal and cleared only by the read thread after the read.

## The fix

`host/port/snd.c` keeps a sent transfer in the count until the game has been through a vblank after the send:

- The driver's writes to the EE go through a hook (`kh1_iop_sif_put`, `iop.c`). A count of 0 that arrives in the frame
  of the send is held back; the word keeps the EE's own count.
- The tick thread takes it off once `kh1_host_frame()` has moved. The boot's first look comes before that vblank, so it
  always sees a non-zero count, whatever the threads' order. There is no time-out.
- It is taken off, not written as 0, so transfers the game has added since are kept.

A bank load's end is therefore seen up to a frame (and a tick) later than before. Only the threaded mode is touched: the
host runner and the null server (`snd=0`) are as they were.

`kh1_snd_count_hold = 0` gives the old behaviour.

## Tests

- Host, the user's own `LIBSSL.IRX` and `se000.dat`: 90 orders, 0 to 40 ticks put between the steps of the hand-over.
  Without the fix all 54 with two or more ticks before the first look hang; with it none of the 90 does.
- Vita3K, `snd=1`, a test build that holds the game thread after the send. Without the fix, 15 ms and 60 ms hang, with
  the console log's own numbers (7 disc reads, 5 RPCs, 34,427 IOP instructions in the queued sends). With it, 5 to
  500 ms all load the title (7 of 7).
- Not measured on a console: the fault is too rare there for a run to say anything.

Most of the autopilot's Vita3K routes run with `snd=0`, the null server, which cannot show this fault. `di` and `startsnd`
(#515) run the real driver, but a hung start still reaches `frames=`: only `HW_FAIL_RE` in `tools/vita/hw.game` fails it
(docs/autopilot-routes.md, "The startsnd route").
