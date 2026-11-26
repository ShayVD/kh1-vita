#!/usr/bin/env bash
# Runs a command in the host test image with this checkout mounted at its own path (so a git worktree's
# .git file and its submodules' relative gitdirs resolve) and, for a worktree, the main repository's .git
# directory read-only beside it.
#   tools/host/docker/run.sh [command...]      default: make test
# LIMIT (seconds, default 5400), NAME (the container's, default kh1-run-<pid>), IMAGE (default kh1-host-test:1) and
# KH1_DOCKER_HOST (default: the kh1fast colima socket) can be set.  An ambient DOCKER_HOST is ignored on purpose
# (#267): on this Mac it is often set to the default colima VM, which also has a kh1-host-test:1 image.
# Exit status: the command's, 124 when the limit ended it, 128+N on signal N.
#
# The time limit ends the container, as in tests/host/linux_selftest.sh (#262): `timeout -k 30 LIMIT` runs the
# command inside, under `docker run --init` (tini as PID 1 passes signals on), and SIGTERM / SIGINT / SIGHUP /
# SIGALRM here run `docker stop` on the named container.  With a terminal on stdin and stdout the container gets
# -it and runs in the foreground (`timeout --foreground`, so the command can read the terminal; then the limit
# does not reach the command's own children); without one, docker run goes in the background so the traps run.
#
# The machine's Docker queue (docs/host-container.md): the script first waits its turn in Encore's queue
# (third_party/encore-docker/tools/docker/queue.py), one container at a time across every port on this Mac, first
# come, first served, and re-runs itself holding the lock until it exits.  LIMIT counts from the container's start,
# not from the wait; an outer alarm counts both.  ENCORE_DQ=0 skips the queue; inside a command that already holds
# it (ENCORE_DQ_HELD) the script runs straight away.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
q=$root/third_party/encore-docker/tools/docker/queue.py
# ENCORE_DQ=0 is checked here too: queue.py then execs the script without setting ENCORE_DQ_HELD, so the
# snippet in Encore's README alone would wrap the script again and again.
[ -n "${ENCORE_DQ_HELD:-}" ] || [ "${ENCORE_DQ:-1}" = 0 ] || ENCORE_DQ_LABEL="kh1-vita: run.sh ${*:-make test}" exec python3 -I "$q" "$0" "$@"
image=${IMAGE:-kh1-host-test:1}
limit=${LIMIT:-5400}
name=${NAME:-kh1-run-$$}
export DOCKER_HOST=${KH1_DOCKER_HOST:-unix://$HOME/.colima/kh1fast/docker.sock}
mounts=(-v "$root:$root")
common=$(cd "$root" && cd "$(git rev-parse --git-common-dir)" && pwd)
case "$common/" in "$root"/*) ;; *) mounts+=(-v "$common:$common:ro") ;; esac
[ $# -gt 0 ] || set -- make test
run=(docker run --rm --init --name "$name" --platform linux/amd64 "${mounts[@]}" -w "$root")

if [ -t 0 ] && [ -t 1 ]; then
  exec "${run[@]}" -it "$image" timeout --foreground -k 30 "$limit" "$@"
fi

stopped=0
stop() {
  stopped=$1
  echo "run.sh: signal $1, stopping container $name" >&2
  docker stop -t 10 "$name" > /dev/null 2>&1 || true
}
trap 'stop 15' TERM; trap 'stop 2' INT; trap 'stop 1' HUP; trap 'stop 14' ALRM

"${run[@]}" "$image" timeout -k 30 "$limit" "$@" &
pid=$!
rc=0
# wait returns early (>128) when a trapped signal comes in; wait again for docker run to see the container go.
while :; do
  wait "$pid" && rc=0 || rc=$?
  kill -0 "$pid" 2> /dev/null || break
done
if [ "$stopped" != 0 ]; then rc=$((128 + stopped)); fi
case $rc in
  124) echo "run.sh: the ${limit}s limit ended the command" >&2 ;;
  137) echo "run.sh: killed (the limit's -k 30 or docker stop)" >&2 ;;
esac
exit "$rc"
