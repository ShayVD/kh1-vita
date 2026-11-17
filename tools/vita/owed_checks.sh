#!/usr/bin/env bash
# The Vita checks owed by road-to-30.md's steps 1, 3 and 6 (sndcore=1, framewait=0 / regmap=1, natp23eye=0), in one
# batch: docs/owed-vita-checks.md. The OWNER runs this, after installing the VPK it names; it installs nothing
# (tools/vita/hw.game sets HW_NO_INSTALL=1: each run refuses unless the Vita's eboot.bin is that VPK's).
#   tools/vita/owed_checks.sh pictures [VITA_IP]   4 runs, ~30 min: the decal route and Traverse Town with pictures
#   tools/vita/owed_checks.sh speed [VITA_IP]      9 runs, ~65 min: both off, sndcore=-1, Destiny Islands, a fight
#   tools/vita/owed_checks.sh gputime [VITA_IP]    3 runs, ~22 min (optional): the GPU's ms by target kind
#   tools/vita/owed_checks.sh report               the tables and picture comparisons from what is there
# VERSION= picks the VPK (default 0.8.180, build/VPK/KH-Vita-$VERSION.vpk); HW_OUT= the log folder (build/hw).
# Every run is the owner's config plus the run's lines, with hw_run.sh's backup and restore of config.txt; the
# batch stops at the first failed run and always ends by putting the owner's files back and comparing config.txt.
set -uo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
V=${VERSION:-0.8.180}
hw=${HW_OUT:-$root/build/hw}
pads=$root/tests/host/pads
tv=$root/tools/vita
mkdir -p "$hw"
ftp() { HW_GAME=$tv/hw.game python3 -I "$root/third_party/vita-port-kit/vita/tools/hw_ftp.py" "$@"; }
base="renderer=native fps=1 wide=1" # pad runs get skipscenes=1 from hw.game (docs/tt-route-skipscenes.md)
tt="frames=7000 goto=3,0,0"
ttshot="shot=5900,1060,2"        # the pause menu (5,900) and the First District's busier view (6,960)
di="distart=1 frames=12000"
fight="frames=6800 goto=3,1,0"
dd="frames=9300 goto=1,0,1 shot=3007,150,20"
cmp_dir() { # A B [--over N]: every picture both runs have
  local a=$1 b=$2 k; shift 2
  for k in $(ls "$a" 2>/dev/null | grep '^vgl-shot-.*\.ppm$'); do
    [ -f "$b/$k" ] && { echo -n "  $k: "; python3 -I "$tv/ppmcmp.py" "$@" "$a/$k" "$b/$k"; }
  done
}
report() {
  local r=$hw/$V
  echo "# $V, Traverse Town (tt_vita.txt goto=3,0,0)"
  python3 -I "$tv/runstat.py" tt $(ls -d $r-tt-* 2>/dev/null)
  echo; echo "# $V, Destiny Islands (distart=1)"
  python3 -I "$tv/runstat.py" di $(ls -d $r-di-* 2>/dev/null)
  echo; echo "# $V, the Second District's fight (tt2_vita.txt goto=3,1,0)"
  python3 -I "$tv/runstat.py" fight $(ls -d $r-fight-* 2>/dev/null)
  if ls -d $r-gt-* >/dev/null 2>&1; then
    echo; echo "# $V, gputime=1 (Traverse Town)"; python3 -I "$tv/runstat.py" tt $(ls -d $r-gt-*)
    grep -a "kh1-vita: gpu time:" $r-gt-def/kh1.log 2>/dev/null | tail -1 | cut -c1-300
  fi
  echo; echo "# pictures"
  echo "two runs of the defaults (the floor: the room's load lands a few frames apart run to run):"; cmp_dir $r-tt-def-1 $r-tt-def-2
  echo "the defaults against regmap=0:"; cmp_dir $r-tt-def-1 $r-tt-regmap0
  echo "decals, the defaults (natp23eye=0) against 0.7.50's natp23eye=0 run (whole on the console):"
  cmp_dir $r-dd-def $hw/0.7.50-dd-eye0 --over 32
  echo "decals, the defaults against 0.7.50's natp23eye=1 run (the white triangle and the pale wedge):"
  cmp_dir $r-dd-def $hw/0.7.50-dd-def --over 32
  echo; grep -a "kh1-vita: sound: core\|kh1-vita: regmap=\|kh1-vgl: framewait\|natp23eye" $r-tt-def-1/kh1.log 2>/dev/null | awk '!s[$0]++' | head -6 | cut -c1-240
}
case "${1:-}" in
  report) report; exit 0 ;;
  pictures|speed|gputime) part=$1 ;;
  *) sed -n '2,10p' "$0"; exit 1 ;;
esac
export VITA_IP=${2:-${VITA_IP:-192.168.1.4}}
export VPK=$root/build/VPK/KH-Vita-$V.vpk
[ -f "$VPK" ] || { echo "no $VPK"; exit 1; }
free() { # wait (HW_LOCK_WAIT s, as hw_run does; default 1800) while another run holds the Vita: hw_ftp refuses then
  local i n=$(( ${HW_LOCK_WAIT:-1800} / 30 ))
  for i in $(seq $n); do ftp ls ux0:data/kh1 >/dev/null 2>&1 && return 0; [ $i = 1 ] && echo "== the Vita is busy: waiting"; sleep 30; done
  echo "== the Vita stayed busy for ${HW_LOCK_WAIT:-1800} s"; return 1
}
cfg=$hw/$V-owner-config
free && ftp get ux0:data/kh1/config.txt "$cfg-before.txt" || { echo "no answer from the Vita at $VITA_IP"; exit 1; }
shasum "$cfg-before.txt"; wc -c < "$cfg-before.txt"
ftp ls ux0:data/kh1 | grep -E "hw-backup" && { echo "a run's .hw-backup files are on the Vita: another run is going or was killed; stop"; exit 1; }
shots() {
  local n
  free || return 1
  for n in $(ftp ls ux0:data/kh1 | awk '$3 ~ /^vgl-shot-.*\.ppm$/ { print $3 }'); do
    ftp get ux0:data/kh1/$n "$1/$n" && ftp rm ux0:data/kh1/$n
  done
}
finish() {
  echo "== restore"
  free
  "$tv/hw_run.sh" --restore
  ftp get ux0:data/kh1/config.txt "$cfg-after.txt" && shasum "$cfg-after.txt"
  cmp "$cfg-before.txt" "$cfg-after.txt" && echo "owner's config.txt: the same as before the batch" || echo "OWNER'S config.txt DIFFERS: look"
  ftp ls ux0:data/kh1 | grep -E 'hw-backup|hw-left|vgl-shot|hw-pad' || true
}
trap finish EXIT
run() { # NAME PAD|- config lines...
  local name=$1 p=$2; shift 2
  local out=$hw/$V-$name
  [ -e "$out/kh1.log" ] && grep -aq 'frames: stop' "$out/kh1.log" && { echo "== $name: already there"; return 0; }
  echo "== $name $(date +%H:%M:%S): $*"
  if [ "$p" = - ]; then "$tv/hw_run.sh" "$out" 900 $base "$@"
  else PAD=$pads/$p "$tv/hw_run.sh" "$out" 900 $base "$@"; fi || { echo "== $name FAILED: stopping the batch"; exit 1; }
  shots "$out"
  sleep 20 # (a start hung once 2 s after the previous kill)
}
case $part in
  pictures)
    run dd-def        di_decal_vita.txt $dd                         # step 6: natp23eye=0, the default
    run tt-def-1      tt_vita.txt $tt $ttshot                       # steps 1 and 3: the defaults
    run tt-regmap0    tt_vita.txt $tt $ttshot regmap=0              # step 3: regmap's pictures
    run tt-def-2      tt_vita.txt $tt $ttshot                       # the defaults again: the floor for the pictures and pictures/s
    ;;
  speed)
    run tt-off-1      tt_vita.txt $tt framewait=1 regmap=0          # step 3: both off
    run tt-snd-1      tt_vita.txt $tt sndcore=-1                    # step 1: the sound floating on cores 0-2
    run tt-off-2      tt_vita.txt $tt framewait=1 regmap=0
    run tt-snd-2      tt_vita.txt $tt sndcore=-1
    run di-def        -           $di
    run di-off        -           $di framewait=1 regmap=0
    run di-snd        -           $di sndcore=-1
    run fight-def     tt2_vita.txt $fight
    run fight-snd     tt2_vita.txt $fight sndcore=-1
    ;;
  gputime)
    run gt-def        tt_vita.txt $tt gputime=1
    run gt-off        tt_vita.txt $tt gputime=1 framewait=1 regmap=0
    run gt-hoist0     tt_vita.txt $tt gputime=1 framewait=1 regmap=0 hoist=0
    ;;
esac
report
