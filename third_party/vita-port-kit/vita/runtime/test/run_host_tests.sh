#!/usr/bin/env bash
# The vita/runtime modules' host tests, with CC (default cc), RUN (a runner such as qemu-arm) and extra flags:
#   vita/runtime/test/run_host_tests.sh [-m32]
#   CC=arm-linux-gnueabihf-gcc RUN="qemu-arm -L /usr/arm-linux-gnueabihf" vita/runtime/test/run_host_tests.sh
set -euo pipefail
r=$(cd "$(dirname "$0")/.." && pwd)
cc=${CC:-cc}
run=(${RUN:-})
o=$(mktemp -d "${TMPDIR:-/tmp}/vpk_tests.XXXXXX")
trap 'rm -rf "$o"' EXIT
flags=(-std=gnu99 -O1 -Wall -Wextra -Werror -U_FORTIFY_SOURCE "$@") # fortified printf calls __printf_chk, past vpk_log_stdio.c
$cc "${flags[@]}" -I"$r/costack" "$r/costack/vpk_costack.c" "$r/costack/test/costack_test.c" -o "$o/costack" && ${run[@]+"${run[@]}"} "$o/costack" > /dev/null && echo "costack_test: ok"
$cc "${flags[@]}" -I"$r/ring" "$r/ring/vpk_ring.c" "$r/ring/test/ring_test.c" -o "$o/ring" && ${run[@]+"${run[@]}"} "$o/ring"
$cc "${flags[@]}" -I"$r/audioout" "$r/audioout/vpk_audio_ring.c" "$r/audioout/test/audio_ring_test.c" -lm -o "$o/audio_ring" && ${run[@]+"${run[@]}"} "$o/audio_ring" | tail -n 1
$cc "${flags[@]}" -I"$r/test/fake_psp2" -I"$r/audioout" "$r/audioout/vpk_audio_ring.c" "$r/audioout/vpk_audio_out.c" "$r/audioout/test/audio_out_test.c" -o "$o/audio_out" && ${run[@]+"${run[@]}"} "$o/audio_out"
$cc "${flags[@]}" -I"$r/discimage" "$r/discimage/vpk_discimage.c" "$r/discimage/test/discimage_test.c" -o "$o/discimage" && ${run[@]+"${run[@]}"} "$o/discimage" "$o"
for m in 1 2; do # 1: no cue-first pass, 2: a cue's first track even if it is audio
  $cc "${flags[@]}" -DDISCIMAGE_MUTANT=$m -I"$r/discimage" "$r/discimage/vpk_discimage.c" "$r/discimage/test/discimage_test.c" -o "$o/discimage_mutant"
  if ${run[@]+"${run[@]}"} "$o/discimage_mutant" "$o" > /dev/null; then echo "discimage_test: mutant $m passed"; exit 1; else echo "discimage_test: mutant $m fails, as it must"; fi
done
$cc "${flags[@]}" -I"$r/test/fake_psp2" -I"$r/touch" "$r/touch/vpk_touch.c" "$r/touch/test/touch_test.c" -o "$o/touch" && ${run[@]+"${run[@]}"} "$o/touch"
$cc "${flags[@]}" -I"$r/modmenu" "$r/modmenu/vpk_menu.c" "$r/modmenu/vpk_menu_panel.c" "$r/modmenu/test/menu_test.c" -o "$o/menu" && ${run[@]+"${run[@]}"} "$o/menu" "$o"
$cc "${flags[@]}" -I"$r/vcount" "$r/vcount/test/vcount_test.c" -o "$o/vcount" && ${run[@]+"${run[@]}"} "$o/vcount" | tail -n 1
$cc "${flags[@]}" -DVCOUNT_MUTANT=1 -I"$r/vcount" "$r/vcount/test/vcount_test.c" -o "$o/vcount_mutant"
if ${run[@]+"${run[@]}"} "$o/vcount_mutant" > /dev/null; then echo "vcount_test: the mutant passed"; exit 1; else echo "vcount_test: the mutant fails, as it must"; fi
$cc "${flags[@]}" -I"$r/config" "$r/config/vpk_config.c" "$r/config/test/config_test.c" -o "$o/config" && (cd "$o" && ${run[@]+"${run[@]}"} ./config)
vm=("$r/log/vpk_log.c" "$r/log/vpk_log_stdio.c" "$r/clocks/vpk_clocks.c" "$r/watchdog/vpk_watchdog.c"
    "$r/procparam/vpk_procparam.c" "$r/costack/vpk_costack.c" "$r/test/vita_modules_test.c")
vmflags=(-Wno-unused-parameter -DVPK_LOG_NO_STDIO_REDIRECT -DVPK_LOG_WRAP_EXIT -I"$r/test/fake_psp2")
$cc "${flags[@]}" "${vmflags[@]}" "${vm[@]}" -o "$o/vita_modules"
${run[@]+"${run[@]}"} "$o/vita_modules"
for m in VPK_LOG_MUTANT VPK_WATCHDOG_MUTANT; do # a full ring that drops lines; a suspend counted as a hang
  $cc "${flags[@]}" "${vmflags[@]}" -D$m=1 "${vm[@]}" -o "$o/vita_modules_mutant"
  if ${run[@]+"${run[@]}"} "$o/vita_modules_mutant" 2> /dev/null; then echo "vita_modules_test: the $m=1 mutant passed"; exit 1; else echo "vita_modules_test: the $m=1 mutant fails, as it must"; fi
done
$cc "${flags[@]}" -I"$r/pacing" "$r/pacing/vpk_pacing.c" "$r/pacing/test/pacing_test.c" -o "$o/pacing" && ${run[@]+"${run[@]}"} "$o/pacing" | tail -n 1
for m in 1 2; do # a full queue's drop that leaves the rest due as they were; no hold (60 / 30 tick by tick)
  $cc "${flags[@]}" -DVPK_PACING_MUTANT=$m -I"$r/pacing" "$r/pacing/vpk_pacing.c" "$r/pacing/test/pacing_test.c" -o "$o/pacing_mutant"
  if ${run[@]+"${run[@]}"} "$o/pacing_mutant" > /dev/null; then echo "pacing_test: the mutant $m passed"; exit 1; else echo "pacing_test: the mutant $m fails, as it must"; fi
done
