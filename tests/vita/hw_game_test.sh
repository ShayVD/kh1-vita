#!/usr/bin/env bash
# tools/vita/hw.game's hw_config_base against vita-port-kit's runner and pretend Vita (third_party/vita-port-kit/
# vita/tools/hw_run.sh, hw_mock.py): a pad route's config.txt pins skipscenes=1 after the owner's lines, whatever
# the owner's mod menu holds (2026-11-16: the card's skipscenes=0 turned tt_vita.txt's START at frame 5,700, in
# Traverse Town's arrival event, into the game's event pause and the picture stood still; docs/tt-route-skipscenes.md).
# The run's own arguments still win, HW_OWNER_MENU=1 keeps the owner's setting, and a run with no pad script is
# the owner's config as it was.  Needs python3 (hw_run.sh: shasum).
#   tests/vita/hw_game_test.sh
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
tools=$root/third_party/vita-port-kit/vita/tools
w=$(cd "$(mktemp -d "${TMPDIR:-/tmp}/hw_game_test.XXXXXX")" && pwd)
trap 'rc=$?; kill $(jobs -p) 2> /dev/null || true; [ "${KEEP:-0}" = 1 ] || rm -rf "$w"; exit $rc' EXIT
fails=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fails=$((fails + 1)); fi; }

# kh1's game file as it is, with only the pretend Vita's timings on top (no quiet wait, a 1 s poll)
mkdir -p "$w/game/tools/vita"
cat > "$w/game/tools/vita/hw.game" <<GAME
source '$root/tools/vita/hw.game'
HW_QUIET_S=0
HW_POLL_S=1
HW_TIMEOUT=60
GAME
# the mock reads plain KEY=VALUE lines only: hand it kh1's paths through the environment
eval "$(grep -E '^HW_(TITLE_ID|DATA|LOG|PAD_NAME)=' "$root/tools/vita/hw.game" | sed 's/^/export /')"
export HW_GAME=$w/game/tools/vita/hw.game HW_STATE=$w/state VITA_IP=127.0.0.1
unset VPK PAD HW_OWNER_MENU 2> /dev/null || true

port=$((20000 + RANDOM % 20000))
python3 -I "$tools/hw_mock.py" "$w/vita" $port $((port + 1)) > "$w/mock.log" 2>&1 &
export VITA_FTP_PORT=$port VITA_CMD_PORT=$((port + 1))
for _ in $(seq 50); do python3 -c "import socket; socket.create_connection(('127.0.0.1', $port), 1)" 2> /dev/null && break; sleep 0.1; done

data=$w/vita/${HW_DATA/://}
app=$w/vita/ux0/app/$HW_TITLE_ID
mkdir -p "$data" "$app"
echo 'owner build' > "$app/eboot.bin"
# the check-only mode (HW_NO_INSTALL=1, hw_run.sh's environment switch): nothing installed, the run goes ahead
# because the installed eboot.bin is HW_EBOOT_SHA1's, so the test needs no VPK whatever hw.game installs
export HW_NO_INSTALL=1
export HW_EBOOT_SHA1=$(python3 -I -c 'import hashlib, sys; print(hashlib.sha1(open(sys.argv[1], "rb").read()).hexdigest())' "$app/eboot.bin")
owner=$'wide=1\nskipscenes=0\npad=ux0:data/kh1/old.txt\n'
printf '%s' "$owner" > "$data/config.txt"
echo '1 - CROSS' > "$w/pad.txt"

run() { # NAME ARGS...: a run to frames=600 on the pretend Vita
  local n=$1; shift
  rc=0; "$tools/hw_run.sh" "$w/out-$n" 30 frames=600 "$@" > "$w/run-$n.txt" 2>&1 || rc=$?
  [ $rc = 0 ] || { echo "  run $n: rc=$rc"; tail -5 "$w/run-$n.txt"; }
}
# NAME KEY VALUE: the run's config.txt as the Vita reads it (vpk_config_read: in order, the last line of a key wins)
seen() { [ "$(grep -E "^$2=" "$w/out-$1/config.txt" | tail -1)" = "$2=$3" ]; }

echo "hw.game's hw_config_base:"
PAD=$w/pad.txt run pad
check "a pad run: the owner's lines but pad=, then skipscenes=1, then the arguments, then pad=" \
  "[ \"\$(grep -v '^#' '$w/out-pad/config.txt' | tr '\n' ' ')\" = 'wide=1 skipscenes=0  skipscenes=1 frames=600 pad=$HW_DATA/$HW_PAD_NAME ' ]"
check "a pad run: the game reads skipscenes=1 over the owner's 0" \
  "seen pad skipscenes 1 && seen pad wide 1 && grep -q 'frames= reached' '$w/out-pad/hw-run.txt'"
check "the owner's config.txt back as it was" "[ \"\$(cat '$data/config.txt')\" = \"\$(printf '%s' \"\$owner\")\" ]"

PAD=$w/pad.txt run arg skipscenes=0
check "a pad run's own skipscenes=0 wins" "seen arg skipscenes 0"

PAD=$w/pad.txt HW_OWNER_MENU=1 run owner
check "HW_OWNER_MENU=1: the owner's skipscenes=0, nothing added" \
  "seen owner skipscenes 0 && ! grep -q 'pad routes' '$w/out-owner/config.txt'"

run nopad
check "no pad script: the owner's lines only" "seen nopad skipscenes 0 && ! grep -q 'pad routes' '$w/out-nopad/config.txt'"

[ $fails = 0 ] && echo "hw_game_test: PASS" || { echo "hw_game_test: $fails FAILED"; exit 1; }
