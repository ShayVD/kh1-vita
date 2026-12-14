# Sourced by bash (not run): this machine's Docker settings and the Docker endpoint that run.sh runs containers on,
# for a game script's own `docker build`, `docker image inspect` and `docker info`.
#   . "$root/third_party/encore/tools/docker/env.sh"
# Sourcing it reads the settings file into the environment (encore_docker_settings) and points DOCKER_HOST at the
# endpoint (encore_docker_endpoint): ENCORE_DOCKER_HOST if set, else the socket of the colima profile
# ENCORE_COLIMA_PROFILE names when that profile is running, else DOCKER_HOST stays as it was. An image built after
# sourcing it is then on the VM where `run.sh --pull never` looks for it. README.md has the settings.
#
# run.sh sources it too, with _encore_docker_lib=1 (the functions only), and passes its `docker run` arguments to
# encore_docker_endpoint, which then keeps the profile only when every bind-mount source is inside a folder it mounts.
# Safe under `set -euo pipefail`; defines only encore_docker_* names.

# encore_docker_settings: export each ENCORE_* setting in the settings file (ENCORE_DOCKER_CONFIG, default
# ~/.config/encore/docker.env; KEY=VALUE lines) that the environment does not set already. The first KEY= line wins;
# a leading ~ is the home directory; nothing else is expanded.
encore_docker_settings() {
  local conf=${ENCORE_DOCKER_CONFIG:-$HOME/.config/encore/docker.env} line k v set_already
  [ -f "$conf" ] || return 0
  while IFS= read -r line || [ -n "$line" ]; do
    case $line in ENCORE_*=*) ;; *) continue ;; esac
    k=${line%%=*} v=${line#*=}
    case $k in *[!A-Z0-9_]*) continue ;; esac
    eval "set_already=\${$k+x}"
    [ -n "$set_already" ] && continue
    case $v in "~") v=$HOME ;; "~/"*) v=$HOME/${v#\~/} ;; esac
    export "$k=$v"
  done < "$conf"
  return 0
}

# encore_docker_source_of PATH: a bind-mount source as an absolute path, or nothing for a named volume.
encore_docker_source_of() {
  local s=$1
  case $s in
    /*) printf '%s' "$s" ;;
    "~"|"~/"*) printf '%s' "$HOME${s#\~}" ;;
    .|./*|..|../*) (cd "$(dirname "$s")" 2> /dev/null && printf '%s/%s' "$(pwd)" "$(basename "$s")") || printf '%s' "$PWD/$s" ;;
  esac
}

# encore_docker_profile_mounts PROFILE: the folders the colima profile mounts, one a line (ENCORE_COLIMA_MOUNTS,
# ':'-separated, else the profile's colima.yaml, else colima's default, the home directory).
encore_docker_profile_mounts() {
  if [ -n "${ENCORE_COLIMA_MOUNTS:-}" ]; then
    tr ':' '\n' <<< "$ENCORE_COLIMA_MOUNTS"
    return 0
  fi
  local yaml="$HOME/.colima/$1/colima.yaml" found= m
  if [ -f "$yaml" ]; then
    found=$(awk '/^mounts:/ { m = 1; next } m && /^[^ #-]/ { m = 0 } m && /location:/ { sub(/.*location:[ ]*/, ""); gsub(/["'\'']/, ""); print }' "$yaml")
  fi
  [ -n "$found" ] || found=$HOME
  while IFS= read -r m; do
    case $m in "~") m=$HOME ;; "~/"*) m=$HOME/${m#\~/} ;; esac
    printf '%s\n' "${m%/}"
  done <<< "$found"
}

# encore_docker_mounts_inside DOCKER-RUN-ARGS...: 0 if every bind-mount source in them is inside one of the folders
# on stdin; else 1, saying which is outside.
encore_docker_mounts_inside() {
  local folders srcs=() prev='' a s src ok f
  folders=$(cat)
  for a in "$@"; do
    s=
    case $prev in -v|--volume) s=${a%%:*} ;; --mount) s=$a ;; esac
    case $a in --volume=*) s=${a#--volume=}; s=${s%%:*} ;; -v?*) s=${a#-v}; s=${s%%:*} ;; --mount=*) s=${a#--mount=} ;; esac
    case $s in *source=*|*src=*) s=,$s; s=${s#*,source=}; s=${s#*,src=}; s=${s%%,*} ;; esac
    [ -n "$s" ] && srcs+=("$s")
    prev=$a
  done
  for s in ${srcs[@]+"${srcs[@]}"}; do
    src=$(encore_docker_source_of "$s")
    [ -n "$src" ] || continue
    ok=0
    while IFS= read -r f; do
      [ -n "$f" ] || continue
      case "$src/" in "$f"/*) ok=1; break ;; esac
    done <<< "$folders"
    [ "$ok" = 1 ] || { echo "encore docker: $src is outside ${ENCORE_COLIMA_PROFILE:-the profile}'s mounts" >&2; return 1; }
  done
  return 0
}

# encore_docker_endpoint [DOCKER-RUN-ARGS...]: export DOCKER_HOST as ENCORE_DOCKER_HOST, else as the socket
# ~/.colima/PROFILE/docker.sock of ENCORE_COLIMA_PROFILE when it is running (and, given `docker run` arguments, every
# bind-mount source in them is inside a folder the profile mounts), else leave it as it was, saying why.
# "As it was" is before any switch to the profile: the first switch keeps the old value in _ENCORE_DOCKER_PREV_HOST
# (exported; empty for unset), so a run.sh started by a script that sourced this file falls back to it, not to the
# profile the script switched to.
encore_docker_endpoint() {
  local sock current
  if [ -n "${ENCORE_DOCKER_HOST:-}" ]; then
    export DOCKER_HOST=$ENCORE_DOCKER_HOST
  elif [ -n "${ENCORE_COLIMA_PROFILE:-}" ]; then
    sock=$HOME/.colima/$ENCORE_COLIMA_PROFILE/docker.sock
    if [ -n "${_ENCORE_DOCKER_PREV_HOST+x}" ] && [ "${DOCKER_HOST:-}" = "unix://$sock" ]; then
      if [ -n "$_ENCORE_DOCKER_PREV_HOST" ]; then export DOCKER_HOST=$_ENCORE_DOCKER_PREV_HOST; else unset DOCKER_HOST; fi
    fi
    current=${DOCKER_HOST:-the default endpoint}   # (no apostrophe inside "${..:-..}": bash 3.2 reads it as a quote)
    if [ ! -S "$sock" ]; then
      echo "encore docker: colima profile $ENCORE_COLIMA_PROFILE is not running; using $current" >&2
    elif [ "$#" = 0 ] || encore_docker_profile_mounts "$ENCORE_COLIMA_PROFILE" | encore_docker_mounts_inside "$@"; then
      [ -n "${_ENCORE_DOCKER_PREV_HOST+x}" ] || export _ENCORE_DOCKER_PREV_HOST=${DOCKER_HOST:-}
      export DOCKER_HOST=unix://$sock
    else
      echo "encore docker: using $current instead" >&2
    fi
  fi
  return 0
}

if [ -z "${_encore_docker_lib:-}" ]; then
  encore_docker_settings
  encore_docker_endpoint
fi
true
