#!/usr/bin/env bash
# The Linux selftest (#262): `make test` in the kh1-host-test container (docs/host-container.md) with a time limit
# that ends the container.
#   tests/host/linux_selftest.sh            the quick set (KH1_SELFTEST_QUICK=1: tests/port_selftest.sh), limit 3600 s
#   tests/host/linux_selftest.sh --full     every test, the ARM NEON ones under qemu-arm too, limit 5400 s
#   tests/host/linux_selftest.sh --link     #420: the quick set's compiles and links, nothing run (KH1_SELFTEST_LINK=1),
#                                           limit 1200 s: the pass the gate should run at merge
#   tests/host/linux_selftest.sh [--full|--link] -- command...   another command in the same container and limit
# LIMIT (seconds), NAME (the container's, default kh1-selftest-<pid>), IMAGE (kh1-host-test:1) and KH1_DOCKER_HOST
# (default: the kh1fast colima socket) can be set.  An ambient DOCKER_HOST is ignored on purpose: on this Mac it is
# often set to the default colima VM (2 CPUs, other projects' containers), which also has a kh1-host-test:1 image.
# The quick limit (#275): a full quick pass takes about 1160 s (19 min) on an idle kh1fast and about 1.45 times
# that (about 1700 s) when the VM is busy (load 25-30), where snapchunk / longcheck slow most.  The old 1200 s
# limit cut busy runs off with no failing test; 2400 s keeps 30% headroom on a busy run and still ends a hang
# in under half the full set's limit.
# #358 (2026-11-27): the quick set has grown; with another selftest container beside it a pass took 2487 s (2162 s
# inside port_selftest.sh, longcheck 257 s against 62 s on a quieter VM), so 2400 s ended a passing run.  3600 s
# keeps about 45% headroom on that and still ends a hang in two thirds of the full set's limit.
# Exit status: the command's, 124 when the limit ended it, 128+N on signal N.
#
# Two guards, so an alarm round this script (or the script being killed) never leaves the container running:
# - inside the container `timeout -k 30 LIMIT` runs the command, under `docker run --init` (tini as PID 1 passes
#   signals on; without it the command is PID 1, which ignores SIGTERM, and `docker stop` waits out its grace);
# - here, SIGTERM / SIGINT / SIGHUP / SIGALRM (perl's alarm) run `docker stop` on the named container.
# The mounts are tools/host/docker/run.sh's: the checkout at its own path and, for a worktree, the main .git.
# Like run.sh, it first waits its turn in the machine's Docker queue (docs/host-container.md); LIMIT counts from the
# container's start, an outer alarm also counts the wait.  ENCORE_DQ=0 skips the queue.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
q=$root/third_party/encore-docker/tools/docker/queue.py
# ENCORE_DQ=0 is checked here too: queue.py then execs the script without setting ENCORE_DQ_HELD, so the
# snippet in Encore's README alone would wrap the script again and again.
[ -n "${ENCORE_DQ_HELD:-}" ] || [ "${ENCORE_DQ:-1}" = 0 ] || ENCORE_DQ_LABEL="kh1-vita: linux_selftest.sh $*" exec python3 -I "$q" "$0" "$@"
quick=1 link=0
if [ "${1:-}" = --full ]; then quick=0; shift
elif [ "${1:-}" = --link ]; then link=1; shift; fi
if [ "${1:-}" = -- ]; then shift; fi
[ $# -gt 0 ] || set -- make test
if [ "$link" = 1 ]; then limit=${LIMIT:-1200}; elif [ "$quick" = 1 ]; then limit=${LIMIT:-3600}; else limit=${LIMIT:-5400}; fi
image=${IMAGE:-kh1-host-test:1}
name=${NAME:-kh1-selftest-$$}
export DOCKER_HOST=${KH1_DOCKER_HOST:-unix://$HOME/.colima/kh1fast/docker.sock}
mounts=(-v "$root:$root")
common=$(cd "$root" && cd "$(git rev-parse --git-common-dir)" && pwd)
case "$common/" in "$root"/*) ;; *) mounts+=(-v "$common:$common:ro") ;; esac

stopped=0
stop() {
  stopped=$1
  echo "linux_selftest: signal $1, stopping container $name" >&2
  docker stop -t 10 "$name" > /dev/null 2>&1 || true
}
trap 'stop 15' TERM; trap 'stop 2' INT; trap 'stop 1' HUP; trap 'stop 14' ALRM

start=$SECONDS
echo "linux_selftest: container $name on $DOCKER_HOST, image $image, KH1_SELFTEST_QUICK=$quick KH1_SELFTEST_LINK=$link, limit ${limit}s: $*"
docker run --rm --init --name "$name" --platform linux/amd64 "${mounts[@]}" -w "$root" \
  -e KH1_SELFTEST_QUICK="$quick" -e KH1_SELFTEST_LINK="$link" -e KH1_SELFTEST_TIME_MIN \
  "$image" timeout -k 30 "$limit" "$@" &
pid=$!
rc=0
# wait returns early (>128) when a trapped signal comes in; wait again for docker run to see the container go.
while :; do
  wait "$pid" && rc=0 || rc=$?
  kill -0 "$pid" 2> /dev/null || break
done
if [ "$stopped" != 0 ]; then rc=$((128 + stopped)); fi
case $rc in
  124) echo "linux_selftest: the ${limit}s limit ended the command" >&2 ;;
  137) echo "linux_selftest: killed (the limit's -k 30 or docker stop)" >&2 ;;
esac
echo "linux_selftest: exit $rc after $((SECONDS - start))s"
exit "$rc"
