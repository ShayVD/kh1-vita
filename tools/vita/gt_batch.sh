#!/bin/bash
# gt_batch.sh: road-to-30 steps 4 and 9's Vita tables (docs/game-thread-tables.md "The Vita batch").
# For the OWNER to run: nothing here installs anything; hw_run.sh refuses unless the Vita's eboot.bin is $VPK's.
#
#   PART=time  (install KH-Vita-0.8.170.vpk first) tools/vita/gt_batch.sh   # 2 runs, ~15 min: vu0rtime=1
#   PART=prof  (install KH-Vita-0.8.171.vpk first) tools/vita/gt_batch.sh   # 3 runs, ~25 min: fnprof=1
#   PART=natobj (0.8.170, optional)              tools/vita/gt_batch.sh   # 1 run, ~8 min: natobj=2 in the First District
#
# Stops at the first failed run; always ends with hw_run.sh --restore.  Logs: $HW/gt-NAME/.
set -u
W=$(cd "$(dirname "$0")/../.." && pwd)
HW=${HW:-$W/build/hw}
export VITA_IP=${VITA_IP:-192.168.1.4}
PART=${PART:-time}
# tt_vita.txt loads the card's newest save (Destiny Islands' Seaside Shack, then the island: the "busier view" /
# horizon is frames 6,560-7,000).  goto=3,0,0 puts the same pad in Traverse Town's First District from frame ~2,840.
BASE="frames=7000 renderer=native fps=1 wide=1"
P=$W/tests/host/pads/tt_vita.txt
cd "$W" || exit 1
run() { # NAME TIMEOUT config...
  local n=$1 t=$2; shift 2
  echo "== $(date +%H:%M:%S) $n: $*"
  PAD=$P tools/vita/hw_run.sh "$HW/gt-$n" "$t" "$@"
  local rc=$?
  echo "== $n rc=$rc, $(grep -ac watchdog "$HW/gt-$n/kh1.log" 2>/dev/null) windows, $(grep -a 'frames: stop' "$HW/gt-$n/kh1.log" 2>/dev/null | tail -1)"
  return $rc
}
ok=1
case $PART in
time)
  export VPK=$W/build/VPK/KH-Vita-0.8.170.vpk
  { run tt-time 900 $BASE goto=3,0,0 vu0rtime=1 &&
    run isl-time 900 $BASE vu0rtime=1; } || ok=0;;
prof)
  export VPK=$W/build/VPK/KH-Vita-0.8.171.vpk
  { run tt-prof 900 $BASE goto=3,0,0 fnprof=1 fnprofstart=3200 fnprofend=6950 &&
    run isl-prof 900 $BASE fnprof=1 fnprofstart=6560 fnprofend=7000 &&
    run islwalk-prof 900 $BASE fnprof=1 fnprofstart=4450 fnprofend=5700; } || ok=0;;
natobj)
  export VPK=$W/build/VPK/KH-Vita-0.8.170.vpk
  run tt-natobj 900 $BASE goto=3,0,0 natobj=2 shot=6900,100,1 || ok=0;;
*) echo "PART=time, prof or natobj"; exit 2;;
esac
[ $ok = 1 ] && r=complete || r="STOPPED at a failed run"; echo "== $(date +%H:%M:%S) batch $r; restoring"
tools/vita/hw_run.sh --restore; echo "== restore rc=$?"
tools/vita/hw_ftp.py get ux0:data/kh1/config.txt "$HW/gt-config-after-$PART.txt" 2>&1 | tail -1
echo "== the Vita's config.txt after the batch ($(wc -c < "$HW/gt-config-after-$PART.txt") bytes; 147 expected):"
cat "$HW/gt-config-after-$PART.txt"
