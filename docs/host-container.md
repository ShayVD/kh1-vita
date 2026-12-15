# The host test container

`make test` (tests/port_selftest.sh) is written for x86-64 Linux: GNU `sed -i`, `gcc -m32` for the 32-bit host
tests, and, when `arm-linux-gnueabihf-gcc` and `qemu-arm` are on the PATH, the NEON sections under qemu-arm. On this
Mac it runs in a Linux container in the `kh1fast` colima profile. The recipe for that image is
`tools/host/docker/Dockerfile` (issue #175).

## What the image has

Debian bookworm (amd64), as the older hand-made `kh1-host-tc` image, with all of its packages plus what `make test`
needed and that image lacked:

| Need | Package(s) |
| --- | --- |
| `make`, `gcc`, `gcc -m32` | make, gcc, lib32gcc-12-dev, libc6-dev-i386 |
| 32-bit runtime, MIPS binutils, valgrind | libc6:i386, libstdc++5:i386, binutils-mips-linux-gnu, valgrind |
| python3 | python3 |
| `shasum` (vita-port-kit's hw_run.sh) | perl |
| `git` (tools/check_no_assets.sh, hw_run.sh) | git |
| ARM cross compiler | gcc-arm-linux-gnueabihf, libc6-dev-armhf-cross |
| `qemu-arm` | qemu-user-static (`qemu-arm` is a wrapper round its `qemu-arm-static`, below) |

Three details:

- `-m32` support is installed as gcc-multilib's two parts, not the `gcc-multilib` package: on Debian
  `gcc-12-multilib` conflicts with `gcc-12-arm-linux-gnueabihf`, and apt refuses to install both.
- `/usr/include/asm` is linked to the x86-64 kernel headers, as `gcc-multilib` would have done (-m32 programs
  include `<asm/errno.h>` through `<errno.h>`).
- `qemu-arm` runs `qemu-arm-static -B 0x100000000 -L /usr/arm-linux-gnueabihf`. In the kh1fast VM (an arm64 VM)
  this amd64 image itself runs emulated, and qemu-arm's default 4 GiB guest space at 0x8000 cannot be reserved
  there (`Unable to reserve 0xfffff000 bytes of virtual address space at 0x8000`); a guest base above 4 GiB
  works. `-R` (a smaller reservation) instead hits an assertion in bookworm's qemu 7.2 (`end - 1 <=
  GUEST_ADDR_MAX`). The flag is passed on the command line rather than as `QEMU_GUEST_BASE`, so the VM's own
  x86 emulation does not pick it up from the environment.
- `git config --system safe.directory '*'`: the checkout is mounted from the Mac under another owner.

## Build

```sh
tools/host/docker/build.sh            # tag kh1-host-test:1
tools/host/docker/build.sh kh1-host-test:2
```

The script uses the kh1fast socket (`unix://$HOME/.colima/kh1fast/docker.sock`) unless `DOCKER_HOST` is set, builds
for `linux/amd64`, and ends with a smoke check (a `-m32` program with libc and libm, a static NEON program under
`qemu-arm`, `shasum`, `git`). It refuses the `kh1-host-tc` tag: other sessions still use that image, and this one
does not replace it. Start the profile first if it is down (`colima start kh1fast`). A first build takes a few
minutes (mostly apt downloads); bump the tag when the recipe changes, so a running session's image is not swapped
under it.

## Run

```sh
tools/host/docker/run.sh                       # make test
tools/host/docker/run.sh bash -c 'make test 2>&1 | tail -n 40'
IMAGE=kh1-host-test:2 tools/host/docker/run.sh
LIMIT=900 NAME=kh1-mine tools/host/docker/run.sh   # another time limit / container name
```

`run.sh` mounts the checkout at its own absolute path (not `/w`) and works there. A git worktree's `.git` is a file
naming the main repository's `.git/worktrees/<name>`, and its submodules' gitdirs are relative paths into that
directory, so for a worktree the script also mounts the main repository's `.git` read-only at its own path. Without
that, `git ls-files` (tools/check_no_assets.sh, the first step of `make test`) fails in the container.

The equivalent by hand, for a plain clone (through the queue, below):

```sh
DOCKER_HOST=unix://$HOME/.colima/kh1fast/docker.sock python3 -I third_party/encore-docker/tools/docker/queue.py \
  docker run --rm --platform linux/amd64 -v "$PWD:$PWD" -w "$PWD" kh1-host-test:1 make test
```

The VM's 4 CPUs are shared with other sessions and other ports; never stop a container you did not start. The
32-bit binaries run under qemu-i386 (Rosetta runs no 32-bit code), so the -m32 sections are slow.

## The machine's Docker queue

kh1-vita, spyro-vita and atv2-vita run their containers on the same 4-CPU kh1fast VM. Two containers that each
expect the whole VM halve each other's CPUs, so every port on this Mac joins one queue: Encore's `tools/docker`,
vendored in `third_party/encore-docker` (its `VENDORED` names the Encore commit; its `tools/docker/README.md` has
the details). It has a directory of its own rather than a path in `third_party/vita-port-kit`, which pins an older
Encore commit for all of its paths: vendoring there would refresh the runtime modules too.

`tools/host/docker/run.sh`, `tools/host/docker/build.sh` and `tests/host/linux_selftest.sh` (so `make test-linux`
and `make test-linux-full`) each wrap themselves once, at the top, in `queue.py`:

- The script waits its turn: one container at a time across every port, first come, first served. The lock is
  `~/.cache/encore/docker.lock`, with tickets in `docker.lock.q/`; it also queues for and holds spyro-vita's older
  `~/.cache/spyro-vita/docker.lock` until every port is switched over. While it waits it prints
  `encore docker queue: N waiting ahead; running: ...` on stderr, with the job that holds the queue.
- Then it runs again from the top holding the lock, and the lock goes when the script exits, however it exits. The
  docker client inherits the descriptor, so a container still running after the script was killed keeps the queue
  until its client exits. Its own `docker run --init`, background run, `timeout` and traps are unchanged, and so
  are the exit statuses.
- `LIMIT` counts from the container's start, not from the wait. An outer alarm (`perl -e 'alarm shift; exec @ARGV'`)
  counts both: a SIGALRM while the script waits ends it with no container started (exit 142).
- `ENCORE_DQ=0` skips the queue (a quick look, or a container that must run beside another). A script started
  inside a command that already holds the queue (`ENCORE_DQ_HELD`) runs straight away, so an outer script wrapped
  in `queue.py` can call these without waiting for itself.
- The daemon is still `KH1_DOCKER_HOST` (default kh1fast); the queue's own VM settings (`ENCORE_COLIMA_PROFILE` in
  `~/.config/encore/docker.env`) apply to Encore's `run.sh` only, which kh1-vita does not call.

Encore's README snippet for the self-wrap checks only `ENCORE_DQ_HELD`. With `ENCORE_DQ=0`, `queue.py` execs the
script without setting it, so the script would wrap itself again, forever (same PID). The kh1 scripts also check
`ENCORE_DQ=0`.

Checked 2026-11-25 on kh1fast with `tools/host/docker/run.sh` and stdin from `/dev/null`. The signal and limit cases
used a private lock (`ENCORE_DOCKER_LOCK` in a scratch folder, `ENCORE_DOCKER_ALSO_LOCK=` empty), so they did not
hold up other ports. Afterwards no `kh1-dqt-*` container and no ticket were left:

| Case | Result |
| --- | --- |
| command `bash -c 'exit 7'` | exit 7 |
| `LIMIT=5`, command `bash -c 'sleep 300 & sleep 300'` | exit 124 (`the 5s limit ended the command`) |
| `kill -TERM` on the script after 10 s, command `sleep 300` | exit 143 after 15 s, container stopped |
| `perl -e 'alarm shift; exec @ARGV' 12 env LIMIT=600 tools/host/docker/run.sh sleep 300` | exit 142 after 19 s, container stopped |
| `kill -TERM` while waiting behind another holder | exit 143 after 4 s, its ticket gone, no container |
| an alarm at 4 s while waiting | exit 142 after 4 s, no container; the next waiter dropped its stale ticket |
| `ENCORE_DQ=0` while the queue is held | ran at once, exit 0 (before the guard above: an endless exec loop) |
| a second run while a 40 s holder holds the queue | `encore docker queue: 0 waiting ahead; running: ... fake holder`, ran when the holder exited, exit 0 |
| `queue.py env tools/host/docker/run.sh ...` (nested in a holder) | ran at once, exit 0 |
| the machine's queue (no private lock), command `bash -c 'nproc; cat /proc/1/comm'` | waited 52 min behind spyro-vita's builds (3, 2, 1, 0 waiting ahead; spyro's older lock honoured), then `4`, `docker-init`, exit 0 |

A `docker run` typed by hand (as in docs/gummi-flight-profile.md) goes through the queue with
`python3 -I third_party/encore-docker/tools/docker/queue.py docker run ...`. To refresh the copy, run
`tools/vendor.sh --dir third_party/encore-docker <this checkout>` from a clean Encore checkout.

**The daemon (#267).** `run.sh` ignores an ambient `DOCKER_HOST` and uses `KH1_DOCKER_HOST`, which defaults to the
kh1fast socket, as `tests/host/linux_selftest.sh` (below) does. On this Mac `DOCKER_HOST` is often set to the
default colima VM (2 CPUs, other projects' containers), which also has a `kh1-host-test:1` image; before #267 a run
went there unnoticed. To run elsewhere on purpose, set `KH1_DOCKER_HOST`.

**The time limit (#267).** `run.sh` has the same two guards as the Linux selftest (below): `docker run --init` with
`timeout -k 30 LIMIT` inside (`LIMIT` defaults to 5400 s, the full run's limit), and `docker stop -t 10` on the
named container (`kh1-run-<pid>` unless `NAME` is set) when the script gets SIGTERM, SIGINT, SIGHUP or SIGALRM. It
exits with the command's status, 124 when the limit ended it, or 128+N on signal N. With a terminal on stdin and
stdout the container runs with `-it` in the foreground and the limit is `timeout --foreground`, so the command can
read the terminal; that form does not kill the command's own children at the limit, and Ctrl-C reaches the
container through its terminal rather than the traps. Under an alarm or from a script, stdin is not a terminal and
the guards above apply.

Checked 2026-11-22 on kh1fast with `DOCKER_HOST` set to the default VM's socket in the environment (stdin from
`/dev/null`). Afterwards `docker --context colima-kh1fast ps -a --filter name=kh1-267` (and the same on the default
VM) listed no container in any case:

| Case | Result |
| --- | --- |
| `LIMIT=10`, command `bash -c 'sleep 300 & sleep 300'` | exit 124 after 10 s |
| command `nproc` | 4 (kh1fast; the default VM has 2), exit 0 |
| `perl -e 'alarm shift; exec @ARGV' 15 env LIMIT=600 tools/host/docker/run.sh sleep 600` | exit 142 after 16 s |
| `kill -TERM` on the script after 15 s | exit 143 after 15 s |
| `KH1_DOCKER_HOST` set to the default VM's socket, command `nproc` | 2, exit 0 |

## The Linux selftest: quick set, full run and time limit (#262)

```sh
make test-linux               # tests/host/linux_selftest.sh: the quick set, 3600 s limit (#275, #358)
make test-linux-full          # tests/host/linux_selftest.sh --full: every test, 5400 s limit
make test-linux-link          # tests/host/linux_selftest.sh --link: every compile and link, nothing run, 1200 s (#420)
LIMIT=900 NAME=kh1-mine tests/host/linux_selftest.sh            # another limit / container name
tests/host/linux_selftest.sh -- bash -c 'make test 2>&1 | tail'  # another command, same container and limit
```

The script runs `make test` in `kh1-host-test:1` on the kh1fast daemon. It mounts the checkout the same way as
`run.sh`, sets `KH1_SELFTEST_QUICK`, and names the container (`kh1-selftest-<pid>` unless `NAME` is set). It exits with the command's status,
124 when the limit ended the command, or 128+N when signal N stopped it.

**The time limit ends the container.** The old way, `perl -e 'alarm shift; exec @ARGV' 3000 docker run ... make
test`, could not stop it. The docker client passes the alarm's SIGALRM on to the container's PID 1, which was
`make`, and PID 1 ignores signals it has no handler for. Checked 2026-11-22: with an alarm at 10 s round
`docker run ... sleep 45`, the run went on and ended normally at 46 s with exit 0. That is how #253's fourth run
reached 90 minutes. The script now has two guards:

- Inside the container: `docker run --init` (tini as PID 1 passes signals on) and `timeout -k 30 LIMIT make test`.
  The limit kills the whole process group, then the container's last process exits and the container goes
  (`--rm`). This guard works even when the script itself is killed with SIGKILL.
- Outside: SIGTERM, SIGINT, SIGHUP and SIGALRM (perl's alarm) make the script run `docker stop -t 10` on the named
  container.

Checked 2026-11-22 on kh1fast. Afterwards `docker ps -a --filter name=kh1-262` listed no container in any of these
cases:

| Case | Result |
| --- | --- |
| `LIMIT=10`, command `bash -c 'sleep 300 & sleep 300'` | exit 124 after 10 s |
| `perl -e 'alarm shift; exec @ARGV' 15 env LIMIT=600 tests/host/linux_selftest.sh -- sleep 600` | exit 142 after 15 s |
| `kill -TERM` on the script after 15 s | exit 143 after 16 s |
| the quick set before its last trim, at the then 1200 s limit | exit 124 after 1200 s |

`make test-linux` puts make between an outer alarm and the script, and make does not pass SIGALRM on. Under an
alarm (the autopilot's `perl -e 'alarm ...'`), call `tests/host/linux_selftest.sh` directly. Or rely on the inner
limit and keep it below the alarm.

**The quick set** (`KH1_SELFTEST_QUICK=1`, which the script sets unless `--full` is given). `make test` without the
variable runs everything as before, on macOS and on Linux. The quick set still builds and runs every `gcc -m32`
test, which is what macOS cannot do. It changes only these:

- The ARM NEON sections under qemu-arm (the cross gcc under Rosetta, the binaries under qemu-arm under Rosetta)
  are skipped. Together they took 677 s of the full run. `make test-linux-full` runs them.
- The long runs take fewer cases: `ovr_test` 50000 (from 200000), `vu0r_native_test` 1000 (4000), `vu0inl_test`
  5000 (20000), and, through the same variable in the C, `gsfast_test` 100 sprites (600), `vu1owe_test` 5000
  sequences (20000) and `gsstore_test` 100 random shapes (400).
- The deliberate-break loops of `ovr_test` (8 breaks) and `vu0inl_test` (4) try only the first and the last break.
- Fifteen runs that nothing after them reads (gsfast's four, blend, fog, sampler, shadergen, gsstore, vu1one,
  vu1chain, vu0r_native, texswz, atest, depth) run in the background, at most `KH1_SELFTEST_JOBS` (3) at a time. So
  does `hw_game_test`. All of them are waited for, and their results checked, at the end (`later` / `later_wait`
  in tests/port_selftest.sh). The rest of the script, mostly emulated gcc, goes on meanwhile on the VM's other CPUs.

**Per-test timing.** Every selftest run now prints `selftest-time: NAME Ns` for each test that took
`KH1_SELFTEST_TIME_MIN` (default 1) seconds or more, and `selftest-time: total Ns` at the end or at a failure. A
DEBUG trap takes the name from the program a gcc line builds, a `"$W/NAME"` or `qemu-arm "$W/NAME"` run, or a
`tools/` or `tests/` script. A test's build and run therefore add up under one name.

**The link-only pass for merges (#420).** `make test-linux-link` (`KH1_SELFTEST_LINK=1`) runs the quick set's
script but only its builds: every `gcc`, the `-m32` ones included, and the copies a compile reads (the mutants'
`sed` copies, the VU0 translator's C). A DEBUG trap under `extdebug` skips every top-level command that runs or
checks a test, and any failing `gcc` fails the pass at once. No -m32 test links with
`--unresolved-symbols=ignore-all` any more (ardalign, discload and ovlcode stub what they reach), so a name that a
linked file starts to need fails the link here, not the run. This is the target the merge gate should run on every
merge into develop: macOS `make test` skips every -m32 test (kb `macos-host-tests-skip-m32-link-breaks-merge`), and
#362, v0.4.0's hashed TrProg and gsmem.c's `psm` all broke the Linux tests unseen. It took 779 s inside the
container (886 s with the no-assets check) on 2026-12-15; `make test-linux` still runs the tests themselves.

### How long it takes (kh1fast)

| Run | Selftest | Whole container run (with the no-assets check, about 75-120 s) |
| --- | --- | --- |
| `make test-linux-full`, idle, 2026-11-22 | 2208 s | 2284 s (38 min), PASS |
| `make test-linux` (quick set), idle, 2026-11-23 | 1044-1142 s | 1162-1222 s (19-20 min), PASS |
| `make test-linux` (quick set), busy VM, 2026-11-23 | 1562 s | 1667 s (28 min), PASS |
| `make test` on macOS (for comparison) | 125 s | |

The quick set took 945 s (16 min) on 2026-11-22. Tests added since then brought a clean pass to about
1160-1220 s, right at the old 1200 s limit, and on 2026-11-23 two quick runs ended at that limit (exit 124)
with no failing test. #275 raised the limit to 2400 s: a busy VM (load 25-30) runs the quick set about 1.45
times slower (about 1700 s), and 2400 s keeps about 30% headroom over that. The full set's 5400 s limit is
unchanged. Logs with per-test timing: runtime/autopilot/runs/auto-275-1/ and auto-273-1/.
#358 (2026-11-27) raised it to 3600 s: the quick set had grown, and beside another selftest container a passing
run took 2487 s (2162 s inside port_selftest.sh), so 2400 s ended it. Logs: runtime/autopilot/runs/issue-358-1/.

The slowest steps of the full run, each with its build. The -m32 binaries run under qemu-i386, and gcc and qemu-arm
run under Rosetta:

| Step | Full run | Quick set |
| --- | --- | --- |
| gsfast_test (600 sprites, then the id / sig runs) | 345 s | 100 sprites, in the background |
| vu0r_native_arm_b (9 broken builds under qemu-arm) | 328 s | skipped (ARM) |
| hw_game_test (vita-port-kit's pretend Vita) | 139 s | in the background |
| gsfast_lz | 64 s | 22 s (build, run in the background) |
| gsstore_arm | 57 s | skipped (ARM) |
| vu0r_native_test (translation, build, run) | 56 s | 48-67 s (1000 cases, run in the background) |
| snapchunk_test / snapback_test (about 25 sources each) | 55 s / 53 s | 57-62 s / 53-68 s |
| cmdbuf_test (about 25 sources) | | 42-44 s |
| gsstore_test | 53 s | in the background |
| blend_test | 51 s | in the background |
| vu0r_native_arm | 48 s | skipped (ARM) |
| ovr_break (8 broken builds) | 43 s | 12 s (2 builds) |
| shadergen_test | 41 s | in the background |
| longcheck (gcc -m32 over the C) | 39 s | 46-49 s |

In the quick set most of the remaining time is emulated gcc compiling the tests, one file after another. At
about 1.5 s a file, no single test dominates. The quick-set figures above are the idle 2026-11-23 runs. On a
busy VM the build-heavy tests slow most: cmdbuf_test took 155 s, batch_test 91 s, snapback_test 73 s,
longcheck 72 s and snapchunk_test 68 s in the 1667 s run, and one run cut off at 1200 s had snapchunk_test at
276 s and longcheck at 224 s. Fewer cases would not shorten these: snapchunk_test, snapback_test and
cmdbuf_test take no case count and their time is mostly emulated gcc building about 25 sources each, longcheck
is a gcc -m32 pass over the game's C, and vu0r_native_test already runs 1000 cases (from 4000) in the
background. The 3600 s limit (#358) leaves about 18 minutes over a busy run. #253's
runs took 50 to 90 minutes. They were full runs, and part of that time was probably the shared VM.

## Host runner switches for the GS worker (#357)

Two `KH1_HOST_*` switches of the host runner (host/null/main.c) for A/B work on the GS worker, in the container or
under qemu-arm (`out/armlinux/kh1-arm-gxm`):

- `KH1_HOST_OPSPLIT=FROM:TO` prints, at exit, the GS worker's time and count by op over frames FROM to TO, in the
  names the Vita's op split uses (`gs worker ops:` in the watchdog log, named by `tools/vita/gsops.py`; the ops are
  listed in docs/gs-worker-ops.md: `w_block`, `w_nmap`, `w_gpu_frame`, `w_native_dir`, ...). The runner names each
  handler from its own ELF symbol table (`/proc/self/exe`), so no `nm` step is needed. Two lines, the GS queue's and
  the recording queue's, most time first, every op (not only those over 1 ms), and a total:

      kh1-host: opsplit frames 3000-3600 (KH1_HOST_OPSPLIT=3000:3600; 1 op in 8 timed, x8)   (#357, before #370)
      kh1-host: opsplit gs worker ops: w_gsq_frame 4576 ms (600), w_nmap 373 ms (4193), w_grec 325 ms (8203),
        w_bdraw 299 ms (9600), w_native_dir 183 ms (6171), ... all 6349 ms (128429)
      kh1-host: opsplit recording ops: r_frame 3094 ms (600), r_nat_dir 387 ms (21792), ... all 4427 ms (160854)

  (one line each in the log; Traverse Town, `tests/host/pads/tt_vita.txt`, the ARM runner under qemu-arm; the line
  above is #357's, before the split below.) The frame ops (`w_gsq_frame` on the host, `w_gpu_frame` on the Vita, and
  `r_frame`) include their waits for the GPU frame's thread. Since #378 the runner makes the `kh1_pipes_recorder()`
  call described below only on digest frames (frame % `KH1_HOST_GSQ_CHECK` == 0); `KH1_HOST_GSQREC=1` makes it on
  every frame op again, as before #378 (see "Checked 2026-12-11 (#378)" below). Since #370 the gs worker line splits the host's frame op
  as `tools/vita/gsops.py` splits the Vita's: `w_gsq_frame (no wait)` is the op's own work and `waiting for the GPU
  thread` its wait. On the host the wait has two parts: pipes.c `kh1_pipes_frame_us[3]` (the "waiting for the GPU
  thread" of the `the frame op:` line, as on the Vita's `gs worker's frame op:` line), and the runner's
  `kh1_pipes_recorder()` call at the top of the frame op. That call syncs the recording queue. With
  `recthread=0` (the GXM stand-in's default) the queue runs on the GPU frame's thread, so the call waits for that
  thread's frame. The Vita's `w_gpu_frame` has no such call. Both are timed on every frame op, not 1 in 8. The wait
  has no call count of its own (its calls are the frame op's). `all` still counts it, and the line ends with the
  worker's work without it. Checked 2026-12-08 (`runtime/autopilot/runs/issue-370-2/run-on.log`, same route and
  window as above):

      kh1-host: opsplit frames 3000-3600 (KH1_HOST_OPSPLIT=3000:3600; 1 op in 8 timed, x8; the frame op every op)
      kh1-host: opsplit gs worker ops: waiting for the GPU thread 359121 ms, w_grec 225 ms (8203), w_nmap 224 ms (4193),
        w_gsq_frame (no wait) 209 ms (600), w_bdraw 139 ms (9600), w_native_dir 114 ms (6171), ...
        all 360344 ms (128429); the worker's work, its waits left out: 1223 ms

  Nearly all the wait falls on the picture frames (3016, 3216, 3418 and 3618 with `KH1_HOST_GXM=201`): each
  waited 54 to 192 s under qemu-arm while the stand-in drew and hashed the picture. #357's 1-in-8 sample
  (4,576 ms) probably missed most of those four frames. The frame op's own work is 209 ms (0.35 ms a frame), below
  `w_grec` and `w_nmap`. `r_frame` on the recording line still includes its wait for the submits before it.

  It turns the op timing on (`kh1_vu1_clock`, as `KH1_HOST_CLOCK=1` does). As on the Vita, 1 op in 8 is timed and
  counted 8 times; the counts are exact. At FROM and TO the game thread waits for the worker and the recording to
  finish (as `KH1_HOST_SENDERS` does), so the window holds exactly those frames' ops. A run that ends inside the
  window reports up to its last frame; one that ends before FROM says so. The times are host times (under qemu, far
  slower than a Vita): use them to compare two host runs, never as a console figure.
- `KH1_HOST_SUBHASH=1` (with `KH1_HOST_GPUQ`) hashes each frame handed to the frame hook (the `subhash:` line at
  exit). Before #357 it replaced the hook, so a run with the GXM stand-in (`KH1_HOST_GXM`) printed no picture
  hashes. It now runs first and then calls the hook it found, so one run prints both the `subhash:` line and the
  `kh1-gxm-mock: frame N: ... target` hashes. The `subhash:` line is printed at exit with or without
  `KH1_HOST_CLOCK` (it used to need it).

Checked 2026-12-01 (`runtime/autopilot/runs/issue-357-1/`): Traverse Town to frame 3,700 with the GXM stand-in
(`KH1_HOST_GXM=201 KH1_HOST_GXM_START=3001 KH1_HOST_GXM_HASH=1`, `KH1_HOST_GSQ_CHECK=50`), once with neither switch
and once with `KH1_HOST_SUBHASH=1 KH1_HOST_OPSPLIT=3000:3600`. Both printed the same 12 picture hashes and the same
74 `gsq digest` lines; the second also printed the `subhash:` and `opsplit` lines. Two runs with the switches gave
the same op counts (their times differ with the VM's load).

Checked 2026-12-08 (#370, `runtime/autopilot/runs/issue-370-2/`): the same route with the split, once with no switch
and once with `KH1_HOST_OPSPLIT=3000:3600`. Both printed the same 74 `gsq digest` lines and the same 4 picture hashes
(`kh1-gxm-mock: frame N: display target`, frames 3014, 3215, 3416, 3617).

Checked 2026-12-11 (#378, `runtime/autopilot/runs/issue-378-1/`): the runner's frame op (`gsq_frame`) now calls
`kh1_pipes_recorder()` only on digest frames, the only frames that print its `ncmd`/`npass`. `KH1_HOST_GSQREC=1`
calls it on every frame op again, as before #378. The opsplit report has a third line that splits the frame op's
wait into the runner's recording-queue sync and pipes.c's own wait (part 3, the Vita's "waiting for the GPU
thread"):

    kh1-host: opsplit the frame op's wait: 731 ms syncing the recording queue for the digest (digest frames only),
      1126726 ms waiting in pipes.c's frame op (part 3)

Two routes with the GXM stand-in, `KH1_HOST_GSQ_CHECK=50` and `KH1_HOST_OPSPLIT=3000:3600`: Traverse Town to frame
3,700 (`KH1_HOST_GXM_START=3001`) and di_jump to frame 6,000 (`KH1_HOST_GXM_START=5001`). Each route ran twice with
the default and twice with `KH1_HOST_GSQREC=1`. Every run printed the same 74 (tt) or 120 (di) `gsq digest` lines
and the same 12 or 15 picture hashes. Waits over the window (second round; four runs shared the VM):

| route | switch | recording-queue sync | part 3 | total wait |
| --- | --- | --- | --- | --- |
| tt | `GSQREC=1` | 1,141,099 ms | 3 ms | 1,141,103 ms |
| tt | default | 731 ms | 1,126,726 ms | 1,127,457 ms |
| di | `GSQREC=1` | 16,096 ms | 3 ms | 16,099 ms |
| di | default | 482 ms | 4,405 ms | 4,887 ms |

On tt the total wait does not change; it moves into part 3. #370 was right that the Vita's `w_gpu_frame` makes no such
call, but the host's split did not overstate the wait. With the frame op on the GPU thread (`recframe=1`, pipes.c
`rq_frame`), a frame op that must change the frame copies waits for the last frame op (`kh1_recq_wait(rq_pos)`),
which includes the picture the stand-in draws. Before #378 the runner's sync took that same wait one step earlier.
On di the total wait drops (16 s to 5 s here; 20 s to 9 s in the first round): frame ops whose copies do not change no
longer wait at all. The host times are qemu-arm times on a shared VM, not console figures.

## Known failures

Checked 2026-11-22 (image `kh1-host-test:1`, kh1fast): the full run and the quick set pass. Before that, the
-m32 section had stopped at `dmawalk_test`, which no longer linked: #229 had added pipes.c's
`kh1_pipes_rep1_n` / `kh1_pipes_rep1_chk` to dmawalk.c's report, and the tests that link dmawalk.c without pipes.c
found neither. tests/host/vu1_none.c now defines both as weak symbols. Only the Linux selftest builds those tests,
so macOS `make test` did not see the failure.

Earlier (2026-11-18), `make test` stopped at ps2mc_test (below). It now passes there.

- Under load, gcc has crashed once in the emulated VM (`internal compiler error: Segmentation fault`) on a file
  that then compiled three times out of three: rerun before suspecting the change.

- `tests/host/ps2mc_test.py` (the memory card reader's mc_test) failed only as a 32-bit binary under qemu-i386
  (directory reads). Issue #171. It passed in both 2026-11-22 runs.
- On macOS itself (not in the container), `make test` used to stop at the first GNU-only `sed -i` in
  tests/port_selftest.sh (issue #170). The script's `sedi` fixed that, and macOS `make test` passes.
