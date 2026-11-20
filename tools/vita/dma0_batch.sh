#!/bin/bash
# dma0_batch.sh: docs/dma-vif-native.md step 0, the walk by kind with today's defaults (natobj=2, natmap=3) on the
# island and in a fight.  Nothing but existing log lines: no new code in the build.
#
#   VITA_IP=... tools/vita/dma0_batch.sh            # 3 runs, ~25 min, with VPK 0.0.184 (or VPK=...)
#   PART=island / PART=fight                        # one stretch only
#
# island: tt_vita.txt loads the card's newest save (Destiny Islands' Seaside Shack) and walks out to the island at
#         frame ~4,284; the walk is frames 4,450-5,700, the busier view 6,560-7,000.  Two runs: the busier view is
#         5-6 windows a run, ~30 % run to run on one row (game-thread-tables.md).
# fight:  tt2_vita.txt with goto=3,1,0: Traverse Town's Second District, fought from frame 4,000; read 4,000-8,000
#         (past ~8,000 the route stops replaying the same, native-objects-renderer.md "The Second District fight").
# Every run has vu0rtime=1 (the builders b3870 / b8198 timed, as gt_batch.sh's PART=time).
#
# Stops at the first failed run; always ends with hw_run.sh --restore.  Logs: $HW/dma0-NAME/kh1.log.  Read them with
#   tools/vita/walkkind.py $HW/dma0-isl1/kh1.log --range walk:4450-5700 --range busier:6560-7000 --senders 8 --md
#   tools/vita/walkkind.py $HW/dma0-fight/kh1.log --range fight:4000-8000 --senders 8 --md
set -u
W=$(cd "$(dirname "$0")/../.." && pwd)
HW=${HW:-$W/build/hw}
export VITA_IP=${VITA_IP:-192.168.1.4}
export VPK=${VPK:-$W/build/VPK/KH-Vita-0.0.184.vpk}
PART=${PART:-all}
BASE="renderer=native fps=1 wide=1 vu0rtime=1"
cd "$W" || exit 1
[ -f "$VPK" ] || { echo "no $VPK"; exit 2; }
run() { # NAME PAD TIMEOUT config...
  local n=$1 p=$2 t=$3; shift 3
  echo "== $(date +%H:%M:%S) $n: $*"
  PAD=$W/tests/host/pads/$p tools/vita/hw_run.sh "$HW/dma0-$n" "$t" "$@"
  local rc=$?
  echo "== $n rc=$rc, $(grep -ac watchdog "$HW/dma0-$n/kh1.log" 2>/dev/null) windows, $(grep -a 'frames: stop' "$HW/dma0-$n/kh1.log" 2>/dev/null | tail -1)"
  return $rc
}
island() { run isl1 tt_vita.txt 900 frames=7000 $BASE && run isl2 tt_vita.txt 900 frames=7000 $BASE; }
fight() { run fight tt2_vita.txt 1000 frames=8100 goto=3,1,0 $BASE; }
ok=1
case $PART in
all) { island && fight; } || ok=0;;
island) island || ok=0;;
fight) fight || ok=0;;
*) echo "PART=all, island or fight"; exit 2;;
esac
[ $ok = 1 ] && r=complete || r="STOPPED at a failed run"; echo "== $(date +%H:%M:%S) batch $r; restoring"
tools/vita/hw_run.sh --restore; echo "== restore rc=$?"
