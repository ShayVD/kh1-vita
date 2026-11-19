#!/usr/bin/env bash
# Run the Vita build on a real PS Vita over Wi-Fi and fetch its log: vita-port-kit's runner
# (third_party/vita-port-kit/vita/tools/hw_run.sh, docs/vita-port-kit.md) with this game's settings (tools/vita/hw.game).
#   VITA_IP=... PAD=tests/host/pads/dive_en.txt tools/vita/hw_run.sh out/hw/a 1800 frames=11600 renderer=native
#   tools/vita/hw_run.sh --restore      put back what a killed run left
# VPK=FILE names the build to run (default out/vita/kh1-decomp.vpk); PAD and VPK need absolute paths or paths from
# here. The run installs VPK's eboot.bin; with HW_NO_INSTALL=1 it installs nothing and refuses unless the Vita's
# eboot.bin is that VPK's.
# A run's config.txt starts with logkeep=0 (#212): the run's launch writes kh1.log over and leaves the owner's
# kh1.log.1 .. kh1.log.N (main.c's log rotation) as they were; the kit's runner sets aside and puts back only kh1.log.
# A logkeep= among the run's own lines comes later and wins. --restore and --put-eboot pass through as they are.
root=$(cd "$(dirname "$0")/../.." && pwd)
kit_run=$root/third_party/vita-port-kit/vita/tools/hw_run.sh
case ${1:-} in
  ''|--restore|--put-eboot) HW_GAME=$root/tools/vita/hw.game exec "$kit_run" "$@" ;;
esac
out=$1; shift
timeout=${1:-}; [ $# -gt 0 ] && shift # the kit's TIMEOUT_S: empty takes its default
HW_GAME=$root/tools/vita/hw.game exec "$kit_run" "$out" "$timeout" logkeep=0 "$@"
