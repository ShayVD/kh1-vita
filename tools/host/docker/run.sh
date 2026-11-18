#!/usr/bin/env bash
# Runs a command in the host test image with this checkout mounted at its own path (so a git worktree's
# .git file and its submodules' relative gitdirs resolve) and, for a worktree, the main repository's .git
# directory read-only beside it.
#   tools/host/docker/run.sh [command...]      default: make test
# IMAGE (default kh1-host-test:1) and DOCKER_HOST (default: the kh1fast colima socket) can be set.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
image=${IMAGE:-kh1-host-test:1}
export DOCKER_HOST=${DOCKER_HOST:-unix://$HOME/.colima/kh1fast/docker.sock}
mounts=(-v "$root:$root")
common=$(cd "$root" && cd "$(git rev-parse --git-common-dir)" && pwd)
case "$common/" in "$root"/*) ;; *) mounts+=(-v "$common:$common:ro") ;; esac
[ $# -gt 0 ] || set -- make test
tty=(); [ -t 0 ] && [ -t 1 ] && tty=(-it)
exec docker run --rm ${tty[@]+"${tty[@]}"} --platform linux/amd64 "${mounts[@]}" -w "$root" "$image" "$@"
