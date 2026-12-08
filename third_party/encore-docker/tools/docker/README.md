# tools/docker: one Docker queue per machine

Several ports share one Mac and its colima VM. Two containers that each expect the whole VM halve each other's
CPUs, and a 4-CPU VM building three games at once takes hours for what takes minutes alone. These scripts give the
machine one queue that every port joins, on one VM.

| Script | What it does |
|---|---|
| `run.sh ARGS...` | `docker run ARGS...`: picks the VM, adds the CPU and memory limits and `--pull never`, waits its turn, runs |
| `queue.py CMD...` | waits its turn, then runs any command holding the queue (a script that starts containers itself) |
| `. env.sh` | sourced: reads the settings and points `DOCKER_HOST` at the VM `run.sh` uses, for a script's own `docker build` |

From spyro-vita `tools/docker/run.sh` @ 663ceeb: PR #253 (one container at a time, on the 4-CPU Rosetta VM) and
#255 (first come, first served). Here the lock is not named after a game, and spyro's values are settings.

## The queue

- **One lock per machine**: `~/.cache/encore/docker.lock` (`ENCORE_DOCKER_LOCK`), held with `flock` for as long as
  the command runs. The descriptor survives the exec, so the kernel releases it exactly when the command exits,
  however it exits.
- **First come, first served**: each waiter leaves a ticket (its start time and PID) in `docker.lock.q/` and
  takes the lock only when its ticket is the oldest live one. `flock` alone wakes waiters in no order, so a session
  that starts builds back to back kept jumping ahead of one that had waited longer (spyro-vita #255).
- **Stale holders and tickets**: a dead holder's lock is released by the kernel with its process. A ticket whose PID
  is gone, or whose PID now names a newer process (the ticket records the process's start time), is removed by the
  next waiter that looks. A waiter stopped with SIGINT, SIGTERM or SIGHUP takes its tickets with it.
- **While waiting** it prints how many tickets are ahead and what is running:
  `encore docker queue: 1 waiting ahead; running: pid 47083 since 09:38:59 in /Users/me/Projects/spyro-vita: ...`.
- **No waiting**: `ENCORE_DQ=0` runs straight away (a quick look inside a container, or a container that must run
  beside another, such as a `--serve` a second container talks to); it sets `ENCORE_DQ_HELD=none` when that is
  empty, so a script that wraps itself (below) does not wrap itself again. A call made inside a command that already
  holds the queue runs straight away too (`ENCORE_DQ_HELD` names its lock), so a script wrapped in `queue.py` can
  start several containers without waiting for itself. `none` names no lock: a child that sets `ENCORE_DQ=1` again
  still queues.
- `ENCORE_DQ_LABEL` names the job in the lock file and in what waiters print (default: the command's last
  arguments).
- **The wait log**: with `ENCORE_DQ_WAITLOG` set to a file, a waiter appends `<pid> begin <unix time>` and
  `<pid> end <unix time>` around each stretch of its wait spent behind another session's job (the holder's session
  id differs from its own, or the holder cannot be read). A wait behind a job of its own session (one `ctest -j`'s
  containers queued behind each other) is the caller's own work and is not logged. port-autopilot's gate sets it
  for each command, so its `--timeout` counts the time a command runs and not the time it queued behind another
  port's batch (spyro-vita #245). Nothing changes for a caller that does not set it.

- **Giving a test slot up**: with `AP_YIELD` set (port-autopilot's `testlock` sets it for its command: `SLOTS:TICKET:PID:LOCK`,
  the runlock's test slot), a waiter that has waited `ENCORE_DQ_YIELD_AFTER` seconds (default 60) behind a job that
  is not the command's own (the holder is not a descendant of `PID`) removes the slot `PID` holds, so the
  port's other tests and gates run while it waits. At its turn it leaves this queue, takes a slot back in runlock's
  order with runlock's first ticket (`TICKET.PID` in `LOCK.q/`: ahead of later arrivals), then queues again with its
  own first ticket, so it never holds this queue while it waits for a slot. Both waits go to `ENCORE_DQ_WAITLOG`.
  `ENCORE_DQ_YIELD=0` keeps the slot. kh1-vita's `make test-linux` held the test slot 2 h behind another port's
  container, and every gate waited on it (kb `test-lock-held-while-queued-for-docker`).

Every copy of these scripts on a machine shares one protocol: the lock path, the `.q` directory beside it, the
ticket name (`%020d-%d`, nanoseconds then PID) and its contents (the start time `ps -o lstart=` prints, or nothing).
Games vendor different Encore commits, so a change to any of these must stay readable by the copies already out.

## The VM and the limits (`run.sh`, `env.sh`)

Settings come from the environment, else from `~/.config/encore/docker.env` (`ENCORE_DOCKER_CONFIG`): `KEY=VALUE`
lines, one machine's choices for every port; the first line for a key wins. A leading `~` is the home directory;
nothing else is expanded. `env.sh` holds the reading of this file and the choice of endpoint; `run.sh` sources it.

| Setting | Default | Meaning |
|---|---|---|
| `ENCORE_DOCKER_HOST` | | the Docker endpoint, always |
| `ENCORE_COLIMA_PROFILE` | | run on this colima profile (`~/.colima/PROFILE/docker.sock`) when it is running and every bind-mount source is inside a folder it mounts; else on `DOCKER_HOST` as it was, with a line saying why |
| `ENCORE_COLIMA_MOUNTS` | the profile's `colima.yaml` `mounts:` (colima's default, the home directory, when it lists none) | those folders, `:`-separated |
| `ENCORE_DOCKER_CPUS` | the whole VM | `--cpus` for every container, unless the caller passes its own |
| `ENCORE_DOCKER_MEMORY` | the whole VM | `--memory` likewise |
| `ENCORE_DOCKER_PULL` | `never` | `--pull`: images must already be on the VM (empty: docker's default) |

Named volumes are not bind mounts and do not count against the profile's folders. The VM's own size is colima's:
`colima start -p PROFILE --cpu 4 --memory 6 --vm-type vz --vz-rosetta --mount-type virtiofs --mount ~/Projects:w`
is what spyro-vita's `kh1fast` is (amd64 images under Rosetta). With one container at a time, leaving
`ENCORE_DOCKER_CPUS` unset gives each container the whole VM; set it only to keep CPUs back for something else.

This Mac's settings file, as spyro-vita used it:

```
ENCORE_COLIMA_PROFILE=kh1fast
```

## Using it from a game

Vendor it like any Encore path ([`docs/consuming.md`](../../docs/consuming.md)):

```bash
tools/vendor.sh ../my-game tools/docker
```

and call `third_party/encore/tools/docker/run.sh` (or `third_party/vita-port-kit/...` in a game vendored before
the rename) where the game called `docker run`. A script that runs its own `docker run` with its own traps (a time
limit that stops the container) wraps itself once instead:

```bash
q=$root/third_party/encore/tools/docker/queue.py
[ -n "${ENCORE_DQ_HELD:-}" ] || [ "${ENCORE_DQ:-1}" = 0 ] || ENCORE_DQ_LABEL="my-game: $*" exec python3 -I "$q" "$0" "$@"
```

Both tests matter: `queue.py` as first shipped (Encore PR #101) skips the queue under `ENCORE_DQ=0` without setting
`ENCORE_DQ_HELD`, and a script guarded on that alone re-execs itself for ever.

A script that also runs its own `docker build`, `docker image inspect` or `docker info` sources `env.sh` first, so
those use the VM `run.sh` will run the container on (else an image is built on one VM and `run.sh --pull never`
looks for it on another):

```bash
. "$root/third_party/encore/tools/docker/env.sh"
docker image inspect my-image > /dev/null 2>&1 || docker build -t my-image tools/docker
"$root/third_party/encore/tools/docker/run.sh" --rm -v "$PWD:$PWD" -w "$PWD" my-image make
```

Sourcing it exports the settings file's `ENCORE_*` settings the environment lacks, then sets `DOCKER_HOST` to
`ENCORE_DOCKER_HOST`, else to the socket of the colima profile `ENCORE_COLIMA_PROFILE` when that profile is running
(saying so when it is not), else leaves it alone. It has no `docker run` arguments, so it does not check bind
mounts; `run.sh` does, and falls back to `DOCKER_HOST` from before the switch (kept in `_ENCORE_DOCKER_PREV_HOST`)
when a mount is outside the profile's folders. It is
safe under `set -euo pipefail`, ignores the sourcing script's own arguments and defines only `encore_docker_*`
names (bash; `encore_docker_endpoint ARGS...` takes `docker run` arguments for the mount check).

CI runners need neither the VM choice nor the queue: a game's workflow keeps its bare `docker run`.

## Switching the ports over

Until every port is on this queue, it also queues for and holds the older locks in `ENCORE_DOCKER_ALSO_LOCK`
(`:`-separated; default spyro-vita's `~/.cache/spyro-vita/docker.lock`; set it empty for none), with tickets in
their `.q` directories in the same format. A spyro checkout still on its own copy of the old queue (a worktree
mid-run, an old branch) and a port on this one therefore never run beside each other, and keep their arrival order
between them. Callers of the old queue from before #255 use bare `flock` and can still jump ahead of waiters, as
they could before.

- **spyro-vita**: vendor `tools/docker`; its `tools/docker/run.sh` becomes a shim that maps its old switches and
  execs the kit's: `SPYRO_DQ=0` or a `TC_PORT` sets `ENCORE_DQ=0`, `SPYRO_DOCKER_HOST` sets `ENCORE_DOCKER_HOST`,
  `ENCORE_COLIMA_PROFILE` defaults to `kh1fast` until the machine's settings file says so. `SPYRO_DQ_LOCK`
  goes (a private lock is `ENCORE_DOCKER_LOCK`). `docs/host-build.md` points here.
- **kh1-vita**: `tools/host/docker/run.sh` wraps itself in `queue.py` as above (it runs `docker run` in the
  background under its own traps, and keeps `KH1_DOCKER_HOST`); `tools/host/docker/build.sh` likewise.
- **atv2-vita**: `tools/decomp/harness/{build,test,run}.sh` and `tools/gsreplay/docker/run.sh` call `run.sh`
  instead of `docker run` (or wrap themselves in `queue.py` where they build an image first). Its own
  `tools/docker/vm.sh` (the endpoint for its `docker build`) can source `env.sh` once it vendors a kit with it.
- **Afterwards**, once no spyro checkout has the old `run.sh` (every worktree merged or gone), the default of
  `ENCORE_DOCKER_ALSO_LOCK` becomes empty.

## Test

`tools/test/docker_queue_test.sh` runs the scripts with private locks and a fake `docker`: three queued jobs run
one at a time in arrival order; a killed holder, a dead waiter's ticket, a ticket whose PID now names another
process and a malformed ticket are cleared; an older-queue ticket and an older-queue `flock` holder are waited for,
and a running job holds the older lock too; a nested call and `ENCORE_DQ=0` do not wait, and a script that wraps
itself runs once under `ENCORE_DQ=0`; `run.sh` picks the profile only when every bind mount is inside its folders,
reads the settings file (the environment wins) and adds the limits; the wait log has a wait behind another
session's job and not one behind the waiter's own session; `env.sh` points a fake `docker build` at the same
VM, ignoring the sourcing script's arguments, and a `run.sh` started after it still falls back. It starts no
container.
