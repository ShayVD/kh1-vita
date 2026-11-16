# watchdog

- `vpk_thread_start(name, entry, prio, stack, cpu_mask)` creates, starts and notes a thread.
- `vpk_thread_note(uid, name)` / `vpk_threads_line(line, size, head)`: each noted thread's CPU time since the last
  line (the kernel's run clock: time another thread took is not counted), the core it last ran on, its affinity
  mask and priority, and its preemptions. Up to 12 threads.
- `vpk_watchdog_start(name, period_us, window, user, prio, cpu_mask)`: a thread that calls `window(user)` every
  `period_us` of wall time, so the log keeps moving when the game thread hangs or the screen is black.

## Hang detection

`vpk_watchdog_run(name, &config, prio, cpu_mask)` is the same thread with spyro-vita's hang watchdog on top
(needs `../log`):

- **Progress:** the game thread calls `vpk_watchdog_progress()` once a frame (and from a menu that pauses the
  frames). The watchdog looks once a `period_us`; no progress for `limit_s` seconds gives one line,
  `vpk-watchdog: hang: no progress for 10 s (limit 10 s) at progress N; game: running on core 0, 998 ms CPU in the
  last 1000 ms; render: waiting on semaphore NAME (count 0, wait type 0x...), 0 ms CPU ...; ...; <the game's text>`:
  every noted thread's state from `sceKernelGetThreadInfo` (running and where, ready, or waiting, and on which
  semaphore, event flag or mutex by name), its CPU time in the last look (about 1000 ms: a spin; 0 ms and a
  semaphore: a lost wake-up), then `hang_text(buf, size, user)`'s breadcrumbs (spyro-vita: its level, gamestate,
  the render thread's command, the mixer's phase). Progress again: `hang: over, progress again after N s`, so a
  long stall can be told from a freeze. Name every thread and semaphore for this.
- **The crash dump:** `dump_after_s` seconds after the hang line, still stuck, it logs that, flushes the log
  (`vpk_log_flush`) and executes an undefined instruction; the Vita writes a `.psp2dmp` with every thread's
  registers and stack (Vita3K writes none and aborts). spyro-vita leaves it on for players (a frozen game must be
  closed anyway) with a `hang_dump=0` key; `dump_after_s` 0 turns it off.
- **Start-up and known stalls:** detection arms when the progress count reaches `arm_at` (spyro-vita: vblank 600,
  past its start-up shader compile of ~10 s); `vpk_watchdog_limit(s)` changes the limit at run time (spyro-vita:
  60 s in its options menu, whose shader compiles took 4-10 s on hardware; 0 while the game holds on purpose).
- **Suspend:** a look that comes more than `gap_s` (3) seconds after the last one means the app was suspended (PS
  button, standby): a line, and the count starts again, so a suspend is never a hang (not yet checked on hardware).
- `VPK_WATCHDOG_DEFAULTS` holds spyro-vita's numbers (a look a second, 10 s, a dump 20 s later, 3 s), from its
  hardware logs: the longest stall outside the menu was 1.2 s. `vpk_watchdog_look` is the rule by itself, for a
  game with its own watchdog loop.

**Priority and cores.** Run it below the game thread's priority but never on the game thread's core, with a mask of
two cores: `SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2`, so one thread spinning on either cannot keep
it from running. spyro-vita runs it at 0xB0 behind its game thread's 0xA0 (its D73), and that caught a real freeze
on hardware: the 16-bit vblank counter's wrap (D90, `../vcount`), where it logged the hang line with the game
thread waiting on the vblank and took the crash dump 20 s later that found the cause. (kh1-decomp's watchdog,
sharing a core with its GPU thread at the same priority, saw its 2 s windows stretch to 10-40 s: that is what the
two-core mask avoids; a higher priority is not needed.)

**From:** kh1-decomp `host/vita/main.c` (`threads_line`, `kh1_vita_thread_note`, the watchdog's thread) @ `e1575e1a`;
the hang detection, thread states, trap and suspend rule from spyro-vita `src/platform/vita/watchdog.c` @ `bb62f38`
(D73), with its breadcrumbs (game-specific) left to `hang_text`, the event flag and mutex names added, and its
count of looks made a count of time. kh1-decomp keeps its own watchdog loop (its window is all game counters) and
uses the threads line and the thread start.

**Test:** `../test/vita_modules_test.c` against fake SDK calls: the threads line; the rule (arming, the hang at 10 s,
the trap at 30 s, a late look that counts, a ten-minute standby that does not, the limit changed or 0); the running
watchdog's lines, with a thread on each kind of wait object, the flush before the trap and the suspend line. The
mutant `-DVPK_WATCHDOG_MUTANT=1` (a suspend counted as time without progress) must fail.
