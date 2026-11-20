#!/usr/bin/env bash
# tools/vita/hw.game's hw_config_base against vita-port-kit's runner and pretend Vita (third_party/vita-port-kit/
# vita/tools/hw_run.sh, hw_mock.py): a pad route's config.txt pins skipscenes=1 after the owner's lines, whatever
# the owner's mod menu holds (2026-11-16: the card's skipscenes=0 turned tt_vita.txt's START at frame 5,700, in
# Traverse Town's arrival event, into the game's event pause and the picture stood still; docs/tt-route-skipscenes.md).
# The run's own arguments still win, HW_OWNER_MENU=1 keeps the owner's setting, and a run with no pad script is
# the owner's config as it was.  Then tools/vita/hw_run.sh, the repo's wrapper (#212, #224): its logkeep=0 leaves the
# owner's config.txt, kh1.log and kh1.log.1 .. .3 as they were, a killed run's --restore too.  Needs python3 (shasum).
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
export VITA_FTP_PORT=$port VITA_CMD_PORT=$((port + 1))
mock=
mock_up() { # (re)start the pretend Vita unless it runs; its card stays in $w/vita
  [ -n "$mock" ] && kill -0 "$mock" 2> /dev/null && return
  python3 -I "$tools/hw_mock.py" "$w/vita" $port $((port + 1)) >> "$w/mock.log" 2>&1 &
  mock=$!
  for _ in $(seq 50); do python3 -c "import socket; socket.create_connection(('127.0.0.1', $port), 1)" 2> /dev/null && break; sleep 0.1; done
}
mock_up
# OUT CMD...: CMD's output in OUT, rc its exit code.  In the kh1-host-test:1 container python3 runs emulated and,
# under load, now and then dies of a segmentation fault (the mock or hw_ftp.py; docs/host-container.md): such a
# run is run again, twice at most, with a restarted mock if it died, and says so.  The checks then judge the last.
attempt() {
  local out=$1 i; shift
  for i in 1 2 3; do
    mock_up
    rc=0; "$@" > "$out" 2>&1 || rc=$?
    if [ $i -lt 3 ] && { grep -q 'Segmentation fault' "$out" || ! kill -0 "$mock" 2> /dev/null; }; then
      echo "  (python3 crashed during $(basename "$out") (rc $rc), the emulator's: run again)"
      mv "$out" "$out.crash$i"; rm -rf "$HW_STATE/hw.lock"
      continue
    fi
    return 0
  done
}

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
  attempt "$w/run-$n.txt" "$tools/hw_run.sh" "$w/out-$n" 30 frames=600 "$@"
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

# #224: tools/vita/hw_run.sh, the repo's wrapper (#212), on the same pretend Vita: a copy of it whose root is the game
# directory above (its hw.game, third_party linked), so it runs the kit's runner with the pretend Vita's timings.
# Its logkeep=0 leaves the owner's kh1.log.1 .. .3 alone; the owner's config.txt, kh1.log and kh1.log.1 .. .3 are
# byte for byte as they were after a run, after a run with its own logkeep=, and after a killed run's --restore.
echo "tools/vita/hw_run.sh (logkeep=0):"
cp "$root/tools/vita/hw_run.sh" "$w/game/tools/vita/hw_run.sh"
ln -s "$root/third_party" "$w/game/third_party"
wrap=$w/game/tools/vita/hw_run.sh
unset HW_GAME PAD # the wrapper names its own hw.game; no pad route
[ "$VITA_IP" = 127.0.0.1 ] || { echo "hw_game_test: VITA_IP is not the pretend Vita's" >&2; exit 1; }
printf 'wide=1\nlogkeep=3\n' > "$data/config.txt"
for n in "" .1 .2 .3; do echo "owner log$n" > "$data/kh1.log$n"; done
owned() { (cd "$data" && for f in config.txt kh1.log kh1.log.1 kh1.log.2 kh1.log.3; do echo "$f $(shasum < "$f")"; done); }
snap() { owned; ls "$data" | sort; }
before=$(snap)

attempt "$w/run-wa.txt" "$wrap" "$w/out-wa" 30 frames=600
check "a wrapper run ends at frames= (rc $rc)" "[ $rc = 0 ] && grep -q 'frames= reached' '$w/out-wa/hw-run.txt'"
check "its config.txt: the owner's lines, then logkeep=0, then the arguments" \
  "[ \"\$(tr '\n' ' ' < '$w/out-wa/config.txt')\" = 'wide=1 logkeep=3  logkeep=0 frames=600 ' ]"
check "the run's log fetched" "grep -q 'frames: stop' '$w/out-wa/kh1.log'"
check "the owner's config.txt, kh1.log, kh1.log.1..3 as they were, nothing else left" "[ \"\$(snap)\" = \"\$before\" ]"

attempt "$w/run-wb.txt" "$wrap" "$w/out-wb" 30 frames=600 logkeep=2
check "a wrapper run's own logkeep=2 wins (rc $rc)" \
  "[ $rc = 0 ] && [ \"\$(grep '^logkeep=' '$w/out-wb/config.txt' | tail -1)\" = logkeep=2 ]"
check "and the owner's files as they were" "[ \"\$(snap)\" = \"\$before\" ]"

# a run killed (kill -9) while the owner's files are set aside, then --restore
mock_up
"$wrap" "$w/out-wc" 30 frames=100000 > "$w/run-wc.txt" 2>&1 &
k=$!
for _ in $(seq 200); do [ -e "$data/kh1.log.hw-backup" ] && [ -e "$data/kh1.log" ] && break; sleep 0.1; done
sleep 1
pkill -9 -P $k 2> /dev/null || true; kill -9 $k 2> /dev/null || true; wait $k 2> /dev/null || true
check "the killed run left kh1.log.hw-backup" "[ -e '$data/kh1.log.hw-backup' ]"
rm -rf "$HW_STATE/hw.lock" # the killed run's lock (its PID gone)
attempt "$w/run-wr.txt" "$wrap" --restore
check "--restore (rc $rc): the owner's config.txt, kh1.log, kh1.log.1..3 as they were" \
  "[ $rc = 0 ] && [ \"\$(owned)\" = \"\$(head -5 <<< \"\$before\")\" ]"

[ $fails = 0 ] && echo "hw_game_test: PASS" || { echo "hw_game_test: $fails FAILED"; for f in "$w"/run-*.txt; do echo "== $f"; tail -8 "$f"; done; exit 1; }
