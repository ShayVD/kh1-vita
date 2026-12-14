#!/usr/bin/env bash
# `docker run ARGS...` on this machine's Docker VM, through its one queue (queue.py): one container at a time, first
# come, first served, whichever port started it. A drop-in for `docker run` in a game's tools/tc and the like.
#   tools/docker/run.sh --rm -v "$PWD:$PWD" -w "$PWD" my-image make
# From spyro-vita tools/docker/run.sh @ 663ceeb (PRs #253, #255), with spyro's values made settings. README.md has
# the settings, how a game uses this and how spyro-vita, kh1-vita and atv2-vita switch over.
#
# Settings come from the environment, else from ~/.config/encore/docker.env (ENCORE_DOCKER_CONFIG; KEY=VALUE lines,
# one machine's choices for every port; a leading ~ is the home directory; nothing else is expanded):
#   ENCORE_DOCKER_HOST     the Docker endpoint, always (overrides the profile below)
#   ENCORE_COLIMA_PROFILE  a colima profile (its socket ~/.colima/PROFILE/docker.sock) to run on when the socket
#                          exists and every bind-mount source is inside a folder the profile mounts; else DOCKER_HOST
#   ENCORE_COLIMA_MOUNTS   those folders, ':'-separated (default: read from the profile's colima.yaml; colima's
#                          default, the home directory, when it lists none)
#   ENCORE_DOCKER_CPUS     --cpus for every container, unless the caller passes its own (default: none, the whole VM)
#   ENCORE_DOCKER_MEMORY   --memory likewise
#   ENCORE_DOCKER_PULL     --pull (default never: images must already be on that VM; empty for docker's default)
# and queue.py's: ENCORE_DOCKER_LOCK, ENCORE_DOCKER_ALSO_LOCK, ENCORE_DQ=0, ENCORE_DQ_LABEL, ENCORE_DQ_POLL.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)

# The settings file, the bind-mount check and the endpoint choice live in env.sh, which a game sources for its own
# `docker build` and `docker image inspect` (README.md), so both pick the same VM.
_encore_docker_lib=1 . "$here/env.sh"
encore_docker_settings
encore_docker_endpoint "$@"

extra=()
has() { local a o=$1; shift; for a in "$@"; do case $a in "$o"|"$o"=*) return 0 ;; esac; done; return 1; }
pull=${ENCORE_DOCKER_PULL-never}
[ -n "$pull" ] && ! has --pull "$@" && extra+=(--pull "$pull")
[ -n "${ENCORE_DOCKER_CPUS:-}" ] && ! has --cpus "$@" && extra+=(--cpus "$ENCORE_DOCKER_CPUS")
[ -n "${ENCORE_DOCKER_MEMORY:-}" ] && ! has --memory "$@" && ! has -m "$@" && extra+=(--memory "$ENCORE_DOCKER_MEMORY")

exec python3 -I "$here/queue.py" docker run ${extra[@]+"${extra[@]}"} "$@"
