#!/usr/bin/env bash
# The port's self-tests (no game data needed unless noted): the renderer, DMA, sound and memory card
# code on made-up input, and the port's checks of the game C in decomp/.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
W="$(mktemp -d)"
# #262: a line `selftest-time: NAME Ns` for each test that took KH1_SELFTEST_TIME_MIN (default 1) seconds or more,
# and the total at the end (or at a failure). A DEBUG trap names the test from the command about to run: the program
# a gcc line builds (-o "$W/NAME"), a "$W/NAME" or qemu-arm "$W/NAME" run, or a tools/ or tests/ script. Everything
# from one such command to the next named one counts to the name (so a test's build and run add up).
T_NAME=setup T_START=$SECONDS T_BEGIN=$SECONDS
T_RE_O='-o "\$W/([A-Za-z0-9_${}]+)"'
T_RE_RUN='^(qemu-arm )?"\$W/([A-Za-z0-9_${}]+)"'
T_RE_SCRIPT='(tools|tests)/[A-Za-z0-9_/]*/([A-Za-z0-9_]+)\.(py|sh)'
t_line() {
  local s=$((SECONDS - T_START))
  if [ "$s" -ge "${KH1_SELFTEST_TIME_MIN:-1}" ]; then echo "selftest-time: $T_NAME ${s}s"; fi
}
t_mark() {
  local n
  if [[ $1 =~ $T_RE_O ]]; then n=${BASH_REMATCH[1]}
  elif [[ $1 =~ $T_RE_RUN ]]; then n=${BASH_REMATCH[2]}
  elif [[ $1 =~ $T_RE_SCRIPT ]]; then n=${BASH_REMATCH[2]}
  else return 0; fi
  case $n in *'$'*) eval "n=$n" ;; esac  # "$W/${t}_arm" in a loop: its value (only names, braces and $ get here)
  if [ "$n" != "$T_NAME" ]; then t_line; T_NAME=$n T_START=$SECONDS; fi
}
trap 't_mark "$BASH_COMMAND"' DEBUG
trap 't_line; echo "selftest-time: total $((SECONDS - T_BEGIN))s"; rm -rf "$W"' EXIT
# #262: KH1_SELFTEST_QUICK=1 (make test-linux, tests/host/linux_selftest.sh) is the quick set for the Linux container,
# where gcc, the -m32 binaries (qemu-i386) and qemu-arm all run emulated: every test still builds and runs except the
# ARM NEON ones under qemu-arm, the long runs take fewer cases, the deliberate-break loops try their first and last
# break, and hw_game_test (as on macOS) runs beside the rest.  Unset (make test, macOS and Linux): everything as before.
QUICK=${KH1_SELFTEST_QUICK:-0}
# #420: KH1_SELFTEST_LINK=1 (make test-linux-link, tests/host/linux_selftest.sh --link) builds every test and runs none:
# the quick set's compiles and links (every gcc, the -m32 ones too; the ARM NEON ones stay with make test-linux-full),
# in a few minutes, for a merge.  A DEBUG trap with extdebug (set +T: not inside functions or $(...)) skips each
# top-level command that runs or checks a test: a built program ("$W/..", qemu-arm), a script, python3 (but the
# translator that writes C a later compile reads), anything that reads a .log, tail / cat / cmp / pc_want / later /
# wait, a message to the terminal and exit.  The rest runs: gcc, the sed / awk / cat > copies a compile reads (a
# mutant's), assignments, tests and loops.  Every gcc must succeed (gcc -m32 must link: the probes are not optional).
LINK=${KH1_SELFTEST_LINK:-0}
if [ "$LINK" = 1 ]; then
  QUICK=1 LINK_N=0
  lo_say() { echo "selftest-link: $*"; }
  gcc() {
    LINK_N=$((LINK_N + 1))
    command gcc "$@" || { lo_say "FAIL: gcc $*" >&2; exit 1; }
  }
  lo_skip() {  # CMD -> 0: skip it
    case $1 in
      'gcc '*|'arm-linux-gnueabihf-gcc '*|lo_*) return 1 ;;
      '"$W/'*|'qemu-'*|'"$ROOT/'*|exit*|later*|wait*|tail*|cmp*|pc_want*) return 0 ;;
      'python3 '*vu0r_translate.py*) return 1 ;;
      'python3 '*) return 0 ;;
      *'.log'*) return 0 ;;
      'cat > '*|'cat >"'*) return 1 ;;
      'cat '*) return 0 ;;
      'echo '*'> "$'*|'printf '*'> "$'*) return 1 ;;
      'echo '*|'printf '*) return 0 ;;
    esac
    return 1
  }
  lo_say "every test's compile and link, nothing run (KH1_SELFTEST_LINK=1)"
  echo 'int main(void) { return 0; }' > "$W/linkm32.c"
  command gcc -m32 -o "$W/linkm32" "$W/linkm32.c" || { lo_say "FAIL: gcc -m32 does not link here" >&2; exit 1; }
  trap 't_mark "$BASH_COMMAND"; ! lo_skip "$BASH_COMMAND"' DEBUG
  shopt -s extdebug; set +T +E
fi
quick() { [ "$QUICK" = 1 ]; }
# the cases a long run takes: quick_n FULL QUICK
quick_n() { if quick; then echo "$2"; else echo "$1"; fi; }
# the deliberate breaks a loop tries: 1..N, or 1 and N in the quick set
breaks() { if quick; then echo 1 "$1"; else seq 1 "$1"; fi; }
# a test's run beside the rest in the quick set: later LOG CMD... runs CMD > LOG; at once otherwise (failing with
# the log, else its last line), and in the quick set in the background, at most KH1_SELFTEST_JOBS (3) at a time,
# waited for at the end (later_wait).  Only for runs whose binary and log nothing after them rebuilds or reads.
LATER=()
later() {
  local log=$1; shift
  if ! quick; then "$@" > "$log" || { cat "$log"; exit 1; }; tail -n 1 "$log"; return 0; fi
  while [ "$(jobs -rp | wc -l)" -ge "${KH1_SELFTEST_JOBS:-3}" ]; do sleep 1; done
  "$@" > "$log" 2>&1 &
  LATER+=("$!:$log")
}
later_wait() {  # (its time, and hw_game_test's wait, is the `selftest-time: later_wait` line)
  local j
  [ ${#LATER[@]} -gt 0 ] || [ -n "${HW_GAME_PID:-}" ] || return 0
  t_line; T_NAME=later_wait T_START=$SECONDS
  for j in ${LATER[@]+"${LATER[@]}"}; do
    wait "${j%%:*}" || { echo "selftest: $(basename "${j#*:}") (run beside the rest) failed:"; cat "${j#*:}"; exit 1; }
    tail -n 1 "${j#*:}"
  done
}
# within SECONDS LOG PROGRAM [ARG...]: the program's exit code, its output in LOG; 124 when it has not ended by then. For the
# Mac's Intel programs (#569): Rosetta's translator can hang (2026-12-29: from one minute to the next no x86_64 program
# started any more), and then no signal ends the program and whoever waits for it waits for ever. So it runs beside the
# script, which looks at the clock and leaves it behind; it holds LOG and nothing of the script's own output
within() {
  local s=$1 log=$2 t=$SECONDS p; shift 2
  "$@" < /dev/null > "$log" 2>&1 & p=$!
  while kill -0 "$p" 2> /dev/null; do
    if [ $((SECONDS - t)) -gt "$s" ]; then kill -9 "$p" 2> /dev/null || true; return 124; fi
    sleep 0.1
  done
  wait "$p"
}
# the ARM NEON sections: the cross gcc and qemu-arm there, and not the quick set
arm_ok() {
  command -v arm-linux-gnueabihf-gcc > /dev/null && command -v qemu-arm > /dev/null || return 1
  if quick; then echo "selftest: quick set: $1 (ARM NEON under qemu-arm) skipped, make test-linux-full runs it"; return 1; fi
}
# In-place sed that works with GNU and BSD sed (BSD rejects a bare -i): the file is the last argument.
sedi() { sed -i.sedi-bak "$@" && rm -f "${!#}.sedi-bak"; }
cd "$W"

# #587. Exercise the pinned game initializer, stubbing only vector copy and mode selection.
sed -n '/^void func_0014d428(/,/^}/p' "$ROOT/decomp/src/obj/class01.c" > "$W/arc.h"
gcc -DKH1_HOST -I"$ROOT/decomp/include" -I"$W" -O2 -Wall -Werror -fno-strict-aliasing \
  -o "$W/jump_arc_test" "$ROOT/tests/host/jump_arc_test.c"
"$W/jump_arc_test"

# #586. Confirm crashrep=0 avoids registration and ordinary errors unwind earlier handlers.
sed -n '/^void kh1_vita_crashrep_init(void)/,/^}/p' "$ROOT/host/vita/crashrep.c" > "$W/crashrep_init.h"
gcc -O2 -Wall -Werror -I"$W" -o "$W/crashrep_init_test" "$ROOT/tests/host/crashrep_init_test.c"
"$W/crashrep_init_test" 0 -1
for mode in 1 2; do
  for fault in -1 0 1 2; do "$W/crashrep_init_test" "$mode" "$fault"; done
done
echo "crashrep_init_test passed 9 cases"

gcc -std=gnu99 -Wall -Wextra -Werror "$ROOT/tests/host/profile_gate_test.c" -o "$W/profile_gate_test"
"$W/profile_gate_test"
gcc -std=gnu99 -Wall -Wextra -Werror "$ROOT/tests/host/present_trace_test.c" -o "$W/present_trace_test"
"$W/present_trace_test"
gcc -std=gnu99 -Wall -Wextra -Werror "$ROOT/tests/host/vu0r_params_test.c" -o "$W/vu0r_params_test"
"$W/vu0r_params_test"

gcc -std=gnu99 -Wall -Wextra -Werror -I"$ROOT/host/vita" \
    "$ROOT/tests/host/vgl_shader_test.c" -o "$W/vgl_shader_test"
"$W/vgl_shader_test"
# #152 (host/vita/progkeys.h, config progwarm=): the file of built GPU programs read back, a bad file refused whole
gcc -std=gnu99 -Wall -Wextra -Werror -I"$ROOT/host/vita" \
    "$ROOT/tests/host/progkeys_test.c" -o "$W/progkeys_test"
"$W/progkeys_test"
# 0.4.7 (host/vita/shaderseed.h, config shaderseed=): the VPK's shader cache seed list, its paths, copied once a set
gcc -std=gnu99 -Wall -Wextra -Werror -I"$ROOT/host/vita" \
    "$ROOT/tests/host/shaderseed_test.c" -o "$W/shaderseed_test"
"$W/shaderseed_test"
# 0.4.9 (host/vita/fastcmp.c, config fastcmp=): the 16-byte memcmp against the host's
gcc -std=gnu99 -O2 -Wall -Wextra -Werror "$ROOT/tests/host/fastcmp_test.c" -o "$W/fastcmp_test"
"$W/fastcmp_test"

# 2026-11-15: the game's square root off the PS2 is the EE's (the root of a negative number's magnitude, no NaN)
gcc -std=gnu99 -Wall -Wextra -Werror -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
    "$ROOT/tests/host/eesqrt_test.c" -o "$W/eesqrt_test" -lm
"$W/eesqrt_test"
# #565: its acosf(0) and acosf(-1) too (host/port/sdk_host.c): the game's own turn and mover, cut out of its files, keep
# the heading of an actor sent straight up (the first Darkside); not with either answer rounded as the libm rounds it
awk '/^\/\* func_(00120bf8|00120cf8|00121748|00121840|00121860) \(/ { p = 1 } p { print } /^}/ { p = 0 }' \
    "$ROOT/src/util/vecutil.c" > "$W/eeacos_turn.h"
awk '/^void func_00121fc4\(/ { p = 1 } p { print } /^}/ { p = 0 }' "$ROOT/host/port/asm_c.c" >> "$W/eeacos_turn.h"
awk '/^f32 func_001dcb00\(/ { p = 1 } p { print } /^}/ { p = 0 }' "$ROOT/src/vm/vm_lib.nofill.c" > "$W/eeacos_mover.h"
sed 's/return 1\.57079625f;/return 1.57079637f;/' "$ROOT/host/port/sdk_host.c" > "$W/eeacos_m1.c"
sed 's/return 3\.1415925f;/return 3.14159274f;/' "$ROOT/host/port/sdk_host.c" > "$W/eeacos_m2.c"
for k in "" _m1 _m2; do
  f="$ROOT/host/port/sdk_host.c"; [ -z "$k" ] || { f="$W/eeacos$k.c"; ! cmp -s "$f" "$ROOT/host/port/sdk_host.c"; }
  gcc -std=gnu99 -O1 -w -DKH1_HOST -I"$W" -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/eeacos_test$k" \
      "$ROOT/tests/host/eeacos_test.c" "$f" "$ROOT/host/port/libvu0.c" -lm -lpthread
done
"$W/eeacos_test" > "$W/eeacos.log" || { cat "$W/eeacos.log"; exit 1; }
grep '^eeacos_test:' "$W/eeacos.log"
for k in _m1 _m2; do ! "$W/eeacos_test$k" > /dev/null || { echo "eeacos_test$k passes"; exit 1; }; done

# Watchdog reports batch their file writes; other threads keep the immediate path.
gcc -std=gnu99 -Wall -Wextra -Werror -I"$ROOT/host/vita" \
    "$ROOT/tests/host/log_batch_test.c" "$ROOT/host/vita/log_batch.c" -o "$W/log_batch_test"
"$W/log_batch_test"
# 0.0.46: the menu's Destiny Islands start: its C string (host/vita/di_start.h) is tests/host/pads/di_start.txt
python3 -I "$ROOT/tools/vita/embed_pad.py" --check
# 2026-11-16: hw_run.sh pins the pad routes' mod-menu settings (tools/vita/hw.game's hw_config_base: skipscenes=1)
# against vita-port-kit's pretend Vita (~1 minute; docs/tt-route-skipscenes.md), then tools/vita/hw_run.sh's logkeep=0 (#212,
# #224): the owner's config.txt and kh1.log .. kh1.log.3 as they were after runs and a killed run's --restore
if [ "$LINK" = 1 ]; then :  # (#420: builds nothing)
elif quick; then  # (beside the rest; waited for at the end)
  "$ROOT/tests/vita/hw_game_test.sh" > "$W/hw_game.log" 2>&1 & HW_GAME_PID=$!
else
  "$ROOT/tests/vita/hw_game_test.sh" > "$W/hw_game.log" 2>&1 || { cat "$W/hw_game.log"; exit 1; }
fi
# 0.0.45: the log's ring (host/vita/log_async.c): lines in order, written by the drain only, a full ring's drops counted.
gcc -std=gnu99 -Wall -Wextra -Werror -DKH1_LOG_ASYNC_TEST -I"$ROOT/host/vita" \
    "$ROOT/tests/host/log_async_test.c" "$ROOT/host/vita/log_async.c" -o "$W/log_async_test"
"$W/log_async_test"
# Issue 168: the frame's work counters (host/vita/perfcount.c on the kit's vpk_perfcount, docs/perfcount.md).  The
# kit's own test, its mutant (totals kept after a line) failing, then perfcount.c on stand-ins for the port's totals:
# a line every 300 frames of each total's change, the flush's short window, and perfcount=0's silence.  #310: the
# emulated work's counters too (natobj's struct zeroed by the watchdog's window between), and `lag`: the GS worker's
# totals moved a frame late with the marks main.c's put_frame puts, which must give the same lines; `lagnomark`, the
# same lateness without marks, must not (the frame that submitted the work is what the marks give).
PCK="$ROOT/third_party/vita-port-kit/vita/runtime/perfcount"
gcc -std=gnu99 -Wall -Wextra -Werror -I"$PCK" "$PCK/vpk_perfcount.c" "$PCK/test/perfcount_test.c" -o "$W/perfcount_test"
"$W/perfcount_test"
gcc -std=gnu99 -w -DVPK_PERFCOUNT_MUTANT=1 -I"$PCK" "$PCK/vpk_perfcount.c" "$PCK/test/perfcount_test.c" -o "$W/perfcount_mutant"
if "$W/perfcount_mutant" > /dev/null; then echo "selftest: perfcount's mutant passed" >&2; exit 1; fi
cat > "$W/perfcount_host.c" << 'PCEOF'
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/gxmrec.h"
#include "platform/vu1.h"
#include "platform/natmap.h"
#include "platform/natobj.h"
#include "vgl_pc.h"
volatile u32 kh1_vita_pc[KH1_PC_PASSES][PC_N], kh1_vita_op_n[KH1_GXM_OPS], kh1_vita_vcopy_kib, kh1_vita_tex_kib;
u32 kh1_dma_img_n, kh1_dma_img_qw, kh1_vu1_drawn, kh1_vu1_kicks_total, kh1_vu1_interp_total;
u32 kh1_ppp_steps_total, kh1_ppp_effects_total, kh1_ppp_parts_total, kh1_ppp_ffwd_total, kh1_ppp_ffwd_steps;
unsigned int kh1_host_cd_reads, kh1_host_cd_sectors;
volatile u32 kh1_vita_gsreads; /* #328 */
/* #310 */
u32 kh1_dma_ch_sends[3], kh1_dma_skip_n[2], kh1_dma_bo_n[8], kh1_dma_bs_n[2], kh1_dma_ra_n[8], kh1_dma_nmc_n[5], kh1_dma_rs_n[8];
u32 kh1_dma_gc_n[10], kh1_dma_blk_n, kh1_ppp_ref_batches, kh1_ppp_ref_busy, kh1_gs_loads, kh1_gs_load_bytes;
u32 kh1_gs_small_n[4], kh1_gs_small_bytes[4], kh1_pipes_clut_n, kh1_gsmem_cp_n, kh1_gsmem_snap_pages, kh1_vu0r_calls[7];
int kh1_vu0r_on = 0xfb, kh1_vu0r_nat = 0x51; /* (builder 2 off: its calls are stubs; 0, 4 and 6 native C) */
KH1NatObjDraw kh1_natobj_drawn;
KH1NatFarStats kh1_natfar_stats;
static u32 runs[4];
static const int nums[4] = { 17, 1, 19, 20 };
int kh1_vu1_prog_stats(int i, int *num, u32 *us, u32 *r, u32 *pairs) {
    if (i < 0 || i >= 4) return 0;
    *num = nums[i], *us = 0, *pairs = 0, *r = runs[i];
    return 1;
}
static char out[16384];
void kh1_vita_log(const char *fmt, ...) {
    va_list ap;
    size_t n = strlen(out);
    va_start(ap, fmt);
    vsnprintf(out + n, sizeof out - n, fmt, ap);
    va_end(ap);
}
extern int kh1_vita_perfcount;
void kh1_vita_perfcount_start(void);
void kh1_vita_perfcount_frame(unsigned long frame);
void kh1_vita_perfcount_flush(void);
int kh1_vita_perfcount_gs_put(void);
void kh1_vita_perfcount_gs_mark(unsigned long frame);
void kh1_vita_perfcount_natobj_window(void);
static void worker(unsigned long f) { /* the GS worker's work for frame f's ops */
    kh1_dma_blk_n += 5, kh1_pipes_clut_n += 2, kh1_gsmem_cp_n += f % 2, kh1_gsmem_snap_pages += 10;
}
int main(int argc, char **argv) {
    unsigned long f;
    int lag = argc > 1 && strncmp(argv[1], "lag", 3) == 0, mark = lag && strcmp(argv[1], "lag") == 0;
    kh1_vita_pc[8][PC_DRAWS] = 1000, kh1_host_cd_reads = 7, kh1_vu1_kicks_total = 50, kh1_ppp_steps_total = 9, kh1_ppp_ffwd_steps = 5; /* totals before the start are not counted */
    kh1_dma_ch_sends[1] = 99, kh1_gsmem_snap_pages = 77, kh1_natobj_drawn.drawn = 11, kh1_dma_blk_n = 5, kh1_gs_load_bytes = 500;
    kh1_vita_perfcount = argc > 1;
    kh1_vita_perfcount_start();
    for (f = 1; f <= 650; f++) {
        kh1_vita_pc[f % KH1_PC_PASSES][PC_DRAWS] += 3; /* every pass's row counts */
        kh1_vita_pc[3][PC_VERTS] += 30, kh1_vita_pc[3][PC_PROG] += 1, kh1_vita_pc[2][PC_RB] += f % 2;
        kh1_vita_op_n[KH1_GXM_TEX_UPLOAD] += 2, kh1_vita_op_n[KH1_GXM_DRAW] += 100; /* (the draw op: not a counter) */
        kh1_dma_img_n += 1, kh1_dma_img_qw += 64, runs[0] += 1, runs[1] += 4, runs[2] += f % 2, kh1_vu1_drawn += 5;
        kh1_host_cd_reads += f == 400, kh1_vu1_kicks_total += 7, kh1_vu1_interp_total += f % 3 == 0;
        kh1_ppp_steps_total += 64, kh1_ppp_effects_total += 2, kh1_ppp_parts_total += 40;
        kh1_ppp_ffwd_total += f % 2, kh1_ppp_ffwd_steps += 63 * (f % 2); /* skip-run frames: odd ones */
        kh1_vita_gsreads += 4; /* #328 */
        /* #310: 10 VIF1 sends, 5 or 6 of them taken at the send; 3 GIF */
        kh1_dma_ch_sends[1] += 10, kh1_dma_ch_sends[2] += 3, kh1_dma_bo_n[0] += 1, kh1_dma_bo_n[1] += 1;
        kh1_dma_ra_n[0] += 1, kh1_dma_ra_n[5] += f % 2, kh1_dma_nmc_n[0] += 2;
        kh1_dma_ra_n[2] += 1, kh1_dma_bo_n[3] += 2, kh1_dma_bo_n[4] += 1; /* paid 3, replayed 1 */
        kh1_natobj_drawn.drawn += 4, kh1_natobj_drawn.no[0] += 1, kh1_natobj_drawn.no[3] += 1;
        kh1_natobj_drawn.built += f % 10 == 0, kh1_natobj_drawn.resets += f % 100 == 0;
        kh1_natfar_stats.key += 2, kh1_natfar_stats.notready += f % 2, kh1_natfar_stats.drawn += 9; /* (drawn: not walked) */
        kh1_dma_gc_n[1] += f % 3 == 0, kh1_dma_gc_n[2] += 1, kh1_dma_gc_n[0] += 7; /* (replayed: not walked) */
        kh1_ppp_ref_batches += 2, kh1_ppp_ref_busy += f % 2;
        kh1_gs_loads += 1, kh1_gs_load_bytes += 3000, kh1_gs_small_n[1] += 2, kh1_gs_small_bytes[1] += 2048;
        kh1_vu0r_calls[0] += 1, kh1_vu0r_calls[1] += 2, kh1_vu0r_calls[2] += 5, kh1_vu0r_calls[4] += 1, kh1_vu0r_calls[5] += 1;
        if (!lag) worker(f);
        kh1_vita_perfcount_frame(f);
        if (f % 120 == 0) { /* the watchdog's [O4] line: natobj's struct zeroed, resets kept (main.c) */
            u32 rs = kh1_natobj_drawn.resets;
            kh1_vita_perfcount_natobj_window();
            memset(&kh1_natobj_drawn, 0, sizeof kh1_natobj_drawn);
            kh1_natobj_drawn.resets = rs;
        }
        if (lag) { /* main.c put_frame's mark; the worker then does the frame before's ops and passes its mark */
            if (mark) kh1_vita_perfcount_gs_put();
            if (f > 1) {
                worker(f - 1);
                if (mark) kh1_vita_perfcount_gs_mark(f - 1);
            }
        }
    }
    if (lag) { /* the stop: main.c syncs the GS queue before the flush */
        worker(650);
        if (mark) kh1_vita_perfcount_gs_mark(650);
    }
    kh1_vita_perfcount_flush();
    fputs(out, stdout);
    return 0;
}
PCEOF
gcc -std=gnu99 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/vita" \
    "$W/perfcount_host.c" "$ROOT/host/vita/perfcount.c" "$PCK/vpk_perfcount.c" -o "$W/perfcount_host"
"$W/perfcount_host" on > "$W/perfcount.log"
pc_want() {
  grep -qxF "$1" "$W/perfcount.log" || { echo "selftest: perfcount: no line '$1'" >&2; cat "$W/perfcount.log" >&2; exit 1; }
}
PCZ="scenes=0 vtx.kib=0 attr.sets=0 uni.uploads=0"
PCE="dma.gif.sends=900 vu1.paid=900 vu1.replayed=300 natobj.native=1200 natobj.chain=600 natobj.built=30 natobj.resets=3 natfar.walked=750 gum.walked=400 gs.blocks=1500 gs.ppp=750 gs.loads=900"
PCF="gs.cluts=600 gs.copies=150 gs.snap.pages=3000 vu0.translated=900 vu1.p17=300 vu1.p19=150 vu1.p20=0"
pc_want "vpk-perfcount: w 1 300 300 draws=900 verts=9000 $PCZ tex.uploads=600 tex.kib=0 prog.binds=300 pipe.sets=0 tgt.uploads=0 clut.readbacks=150 gs.stores=300 gs.store.qw=19200 vu1.runs=1650 vu1.native=1500 cd.reads=0 cd.sectors=0 vu1.kicks=2100 vu1.interp=100 ppp.steps=19200 ppp.effects=600 ppp.parts=12000 ppp.ffwd=150 ppp.ffwd.steps=9450 gpu.gsreads=1200 dma.v1.walked=1350 dma.v1.native=1650 $PCE gs.load.kib=1478 $PCF"
pc_want "vpk-perfcount: w 301 600 300 draws=900 verts=9000 $PCZ tex.uploads=600 tex.kib=0 prog.binds=300 pipe.sets=0 tgt.uploads=0 clut.readbacks=150 gs.stores=300 gs.store.qw=19200 vu1.runs=1650 vu1.native=1500 cd.reads=1 cd.sectors=0 vu1.kicks=2100 vu1.interp=100 ppp.steps=19200 ppp.effects=600 ppp.parts=12000 ppp.ffwd=150 ppp.ffwd.steps=9450 gpu.gsreads=1200 dma.v1.walked=1350 dma.v1.native=1650 $PCE gs.load.kib=1479 $PCF"
pc_want "vpk-perfcount: w 601 650 50 draws=150 verts=1500 $PCZ tex.uploads=100 tex.kib=0 prog.binds=50 pipe.sets=0 tgt.uploads=0 clut.readbacks=25 gs.stores=50 gs.store.qw=3200 vu1.runs=275 vu1.native=250 cd.reads=0 cd.sectors=0 vu1.kicks=350 vu1.interp=16 ppp.steps=3200 ppp.effects=100 ppp.parts=2000 ppp.ffwd=25 ppp.ffwd.steps=1575 gpu.gsreads=200 dma.v1.walked=225 dma.v1.native=275 dma.gif.sends=150 vu1.paid=150 vu1.replayed=50 natobj.native=200 natobj.chain=100 natobj.built=5 natobj.resets=0 natfar.walked=125 gum.walked=66 gs.blocks=250 gs.ppp=125 gs.loads=150 gs.load.kib=247 gs.cluts=100 gs.copies=25 gs.snap.pages=500 vu0.translated=150 vu1.p17=50 vu1.p19=25 vu1.p20=0"
[ "$(grep -c '^vpk-perfcount: ' "$W/perfcount.log")" = 3 ] || { echo "selftest: perfcount: not 3 lines" >&2; cat "$W/perfcount.log" >&2; exit 1; }
"$W/perfcount_host" lag > "$W/perfcount_lag.log"
cmp -s "$W/perfcount.log" "$W/perfcount_lag.log" || { echo "selftest: perfcount: the worker's marks did not give the submitting frames' lines" >&2; diff "$W/perfcount.log" "$W/perfcount_lag.log" >&2; exit 1; }
"$W/perfcount_host" lagnomark > "$W/perfcount_lagnm.log"
if cmp -s "$W/perfcount.log" "$W/perfcount_lagnm.log"; then echo "selftest: perfcount: a late worker without marks gave the same lines" >&2; exit 1; fi
"$W/perfcount_host" > "$W/perfcount_off.log"
[ ! -s "$W/perfcount_off.log" ] || { echo "selftest: perfcount=0 still logged" >&2; cat "$W/perfcount_off.log" >&2; exit 1; }
echo "perfcount: PASS (the kit's test and mutant, 3 windows of 48 counters, the worker's by their marks, perfcount=0 silent)"

# The HUD's anchor table against the C (tools/host/hudcheck.py, session 93): every environment src/hud
# sends is an anchor or a marker, and a table missing one fails.
python3 -I "$ROOT/tools/host/hudcheck.py" > "$W/hud.log" || { cat "$W/hud.log"; exit 1; }
tail -n 1 "$W/hud.log"
sed '/D_00669070, -1/d' "$ROOT/host/port/hudanchor.c" > "$W/hudanchor_missing.c"
if python3 -I "$ROOT/tools/host/hudcheck.py" --table "$W/hudanchor_missing.c" > "$W/hud_missing.log"; then
  echo "selftest: hudcheck missed a HUD environment left out of the table" >&2; exit 1
fi
# session 94: a staging send under no environment fails (the minigame timer's send taken out)
mkdir -p "$W/hudneg/src" && cp -r "$ROOT/src/hud" "$W/hudneg/src/"
sedi '/func_00237018(&D_00669070, 0x16, 1);/d' "$W/hudneg/src/hud/timer.c"
if python3 -I "$ROOT/tools/host/hudcheck.py" --src "$W/hudneg/src" > "$W/hud_neg.log" ||
   ! grep -q 'D_006691D4 .*follows no environment send' "$W/hud_neg.log"; then
  echo "selftest: hudcheck missed a staging send under no environment" >&2; cat "$W/hud_neg.log" >&2; exit 1
fi
# session 95: a staging send outside src/hud that OTHER_STAGES does not name fails (prim.c's buffer renamed)
mkdir -p "$W/hudneg2/src/gfx" && cp -r "$ROOT/src/hud" "$W/hudneg2/src/"
sed 's/D_00648070/D_00648080/g' "$ROOT/src/gfx/prim.c" > "$W/hudneg2/src/gfx/prim.c"
if python3 -I "$ROOT/tools/host/hudcheck.py" --src "$W/hudneg2/src" > "$W/hud_neg2.log" ||
   ! grep -q 'D_00648080 .*outside src/hud and OTHER_STAGES does not name it' "$W/hud_neg2.log"; then
  echo "selftest: hudcheck missed a staging send outside src/hud" >&2; cat "$W/hud_neg2.log" >&2; exit 1
fi
# session 112: a long literal shifted by 32 or more (32-bit on the host) fails tools/host/longcheck.py
# (and, when gcc -m32 works, a 32-bit variable shifted so: gcc's shift-count warning)
LONGCC=(); echo 'int x;' > "$W/m32.c"; gcc -m32 -fsyntax-only "$W/m32.c" 2> /dev/null && LONGCC=(--cc gcc)
python3 -I "$ROOT/tools/host/longcheck.py" "${LONGCC[@]}" > "$W/long.log" || { cat "$W/long.log"; exit 1; }
tail -n 1 "$W/long.log"
mkdir -p "$W/longneg/obj" && sed 's/1ULL << 61;/1UL << 61;/' "$ROOT/src/obj/objdraw.nostrict.c" > "$W/longneg/obj/objdraw.nostrict.c"
if python3 -I "$ROOT/tools/host/longcheck.py" --src "$W/longneg" > "$W/long_neg.log" ||
   ! grep -q 'objdraw.nostrict.c:98: 1UL << 61' "$W/long_neg.log"; then
  echo "selftest: longcheck missed 1UL << 61" >&2; cat "$W/long_neg.log" >&2; exit 1
fi
# session 113: sizeof(long) (8 on the EE, 4 on the host) fails too
mkdir -p "$W/longneg2" && echo 'int f(void) { return sizeof(long); }' > "$W/longneg2/f.c"
if python3 -I "$ROOT/tools/host/longcheck.py" --src "$W/longneg2" > "$W/long_neg2.log" ||
   ! grep -q 'f.c:1: sizeof(long)' "$W/long_neg2.log"; then
  echo "selftest: longcheck missed sizeof(long)" >&2; cat "$W/long_neg2.log" >&2; exit 1
fi
# session 113: the CLUTs the windows' and text's packets read, from the C (tools/host/clutcheck.py); a window
# part whose palette 4 is read after its TEX2's CLD 2 load is taken away fails
python3 -I "$ROOT/tools/host/clutcheck.py" > "$W/clut.log" || { cat "$W/clut.log"; exit 1; }
tail -n 1 "$W/clut.log"
mkdir -p "$W/clutneg/src" && cp -r "$ROOT/src/text" "$W/clutneg/src/"
sedi 's/p\[6\] = 0x4007bf8001300000;/p[6] = 0x0007bf8001300000;/' "$W/clutneg/src/text/winpart.nostrict.c"
if python3 -I "$ROOT/tools/host/clutcheck.py" --src "$W/clutneg/src" > "$W/clut_neg.log" ||
   ! grep -q 'func_00202300 .*reads the CLUT 0x3DFC (CSA 4)' "$W/clut_neg.log"; then
  echo "selftest: clutcheck missed a window part's CLUT load taken away" >&2; cat "$W/clut_neg.log" >&2; exit 1
fi
# session 114: the HUD's TEX0 pair whose first word no longer loads (CLD 0), and a timer TEX0 stored into a word
# DESCRIPTORS does not list, and a field-text glyph TEX0 whose CLD 1 is taken away, fail
mkdir -p "$W/clutneg2/src" && cp -r "$ROOT/src/hud" "$ROOT/src/text" "$W/clutneg2/src/"
sedi 's/case 0: \*p = (u64)tbp << 37 | 0x2000000665423600;/case 0: *p = (u64)tbp << 37 | 0x0000000665423600;/' "$W/clutneg2/src/text/fldtext.c"
sedi 's/t->f61 = 1;/t->f61 = 0;/' "$W/clutneg2/src/hud/ui.c"
sedi 's/D_00669338 = 0x0607400621413600;/D_00669340 = 0x0607400621413600;/' "$W/clutneg2/src/hud/timer.nostrict.c"
if python3 -I "$ROOT/tools/host/clutcheck.py" --src "$W/clutneg2/src" > "$W/clut_neg2.log" ||
   ! grep -q 'func_0024aa48 .*no longer matches' "$W/clut_neg2.log" ||
   ! grep -q 'stored into D_00669340 with no register' "$W/clut_neg2.log" ||
   ! grep -q 'D_00669338: in DESCRIPTORS, but no TEX value' "$W/clut_neg2.log" ||
   ! grep -q 'func_0010c5c8 .*stored into p with no register' "$W/clut_neg2.log"; then
  echo "selftest: clutcheck missed a broken HUD TEX0 pair, an unlisted stored TEX0 or a glyph TEX0 that no longer loads" >&2; cat "$W/clut_neg2.log" >&2; exit 1
fi
# session 115: every CLUT the C uploads into GS memory, and when (tools/host/clutupload.py); a CLUT upload in a
# function REVIEWED does not list, and a listed one whose upload is gone, fail
python3 -I "$ROOT/tools/host/clutupload.py" > "$W/clutup.log" || { cat "$W/clutup.log"; exit 1; }
tail -n 1 "$W/clutup.log"
mkdir -p "$W/clutupneg/src" && cp -r "$ROOT/src/hud" "$W/clutupneg/src/"
sedi 's/^void func_002393d8(void) {/void func_002393d0(void) {/' "$W/clutupneg/src/hud/hud.c"
sedi 's/PlatGsSetDefLoadImage(&li, 0x3FD8, 1, 0, 0, 0, 16, 16);/PlatGsSetDefLoadImage(\&li, 0x3FD8, 1, 0, 0, 0, 64, 16);/' "$W/clutupneg/src/hud/hud.c"
if python3 -I "$ROOT/tools/host/clutupload.py" --src "$W/clutupneg/src" > "$W/clutup_neg.log" ||
   ! grep -q 'func_002393d0 (hud/hud.c): uploads a CLUT but is not in REVIEWED' "$W/clutup_neg.log" ||
   ! grep -q 'func_00239368: in REVIEWED but no CLUT upload found' "$W/clutup_neg.log"; then
  echo "selftest: clutupload missed an unlisted CLUT upload or a listed one taken away" >&2; cat "$W/clutup_neg.log" >&2; exit 1
fi
# session 140: the memory card as a directory (host/port/mc_dir.c) and the card image reader (its C
# test builds with gcc -m32, or the plain gcc when that fails)
python3 -I "$ROOT/tests/host/ps2mc_test.py" > "$W/ps2mc.log" || { cat "$W/ps2mc.log"; exit 1; }
tail -n 1 "$W/ps2mc.log"
# #531 (host/port/mc_dir.c, docs/decomp-overreads.md "D_006450C0"): the search for the save folders, "BISLPS-25198-??",
# lists those that end in 01 to 99 and leaves the others out, says so once, and no other search changes.  On made-up
# empty folders in $W; then against copies of mc_dir.c with the rule broken, which must each fail it.
MCNAMESCC=(-std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${MCNAMESCC[@]}" -DMC_DIR_C="\"$ROOT/host/port/mc_dir.c\"" -o "$W/mcnames_test" "$ROOT/tests/host/mcnames_test.c"
mkdir "$W/mcnames"
"$W/mcnames_test" "$W/mcnames" > "$W/mcnames.log" 2>&1 || { cat "$W/mcnames.log"; exit 1; }
tail -n 1 "$W/mcnames.log"
# the mutants: NAME|sed expression on mc_dir.c (each must change exactly one line)
MCNAMES_MUT=('no folder left out|s/^        if (saves && !mc_numbered(de->d_name)) {/        if (0) {/'
             "00 listed|s/ && (s\[0\] != '0' || s\[1\] != '0');/;/"
             "the tens not looked at|s/^    return s\[0\] >= '0' && s\[0\] <= '9' && /    return /"
             "the ones not looked at|s/ && s\[1\] >= '0' && s\[1\] <= '9' && / \&\& /"
             "09 to 99 left out|s/ && s\[1\] <= '9' && / \&\& s[1] < '9' \&\& /"
             'every search cut|s/^    saves = strcmp(pat, MC_SAVES) == 0;/    saves = 1;/'
             'a folder left out takes a place|s/^        if (i >= room) continue;/        if (i >= room - left) continue;/'
             'the first 64 names only|s/^    room = maxent - n;/    room = maxent < 64 ? maxent - n : 64 - n;/'
             'a full table takes no more names|s/^        if (i >= room) continue;/        if (i >= room || nde == room) continue;/'
             'one name too many|s/^        if (i >= room) continue;/        if (i > room) continue;/'
             "the folder's own order|s/, de->d_name) > 0; i--);/, de->d_name) > 256; i--);/"
             'said at every search|s/^        said = 1;/        said = 0;/')
for m in "${MCNAMES_MUT[@]}"; do
  sed "${m#*|}" "$ROOT/host/port/mc_dir.c" > "$W/mc_dir_mut.c"
  [ "$(diff "$ROOT/host/port/mc_dir.c" "$W/mc_dir_mut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: mcnames mutant ${m%%|*} no longer applies to host/port/mc_dir.c" >&2; exit 1; }
  gcc "${MCNAMESCC[@]}" -DMC_DIR_C="\"$W/mc_dir_mut.c\"" -o "$W/mcnames_mut" "$ROOT/tests/host/mcnames_test.c"
  rm -rf "$W/mcnames"
  mkdir "$W/mcnames"
  if "$W/mcnames_mut" "$W/mcnames" > "$W/mcnames_mut.log" 2>&1; then
    echo "mcnames_test: mutant ${m%%|*} not caught" >&2; exit 1
  fi
done
echo "mcnames_test: the mutants caught (${#MCNAMES_MUT[@]} of ${#MCNAMES_MUT[@]})"
# 2026-11-16 (triage ticket 2): an undefined return value in the game's C (tools/vita/returncheck.py, which
# tools/vita/build.py runs on every game file it compiles). The allow-list's rows name real functions; gcc's two
# diagnostics are read (a canned output, any host compiler) and an unlisted hit fails, a listed one passes.
python3 -I "$ROOT/tools/vita/returncheck.py" --lint
cat > "$W/ret.err" <<'EOF'
src/game/x.c: In function 'func_00000001':
src/game/x.c:4:9: warning: 'return' with no value, in function returning non-void [-Wreturn-mismatch]
src/game/x.c: In function 'func_00000002':
src/game/x.c:9:1: warning: control reaches end of non-void function [-Wreturn-type]
EOF
printf '# none\n' > "$W/ret_none.tsv"
if python3 -I "$ROOT/tools/vita/returncheck.py" --stderr "$W/ret.err" --allow "$W/ret_none.tsv" > "$W/ret.log" ||
   ! grep -q 'x.c:4: func_00000001: a bare' "$W/ret.log" || ! grep -q 'x.c:9: func_00000002: falls off' "$W/ret.log"; then
  echo "selftest: returncheck missed an undefined return value" >&2; cat "$W/ret.log" >&2; exit 1
fi
printf 'src/game/x.c\tfunc_00000001\tno-value\twhy\nsrc/game/x.c\tfunc_00000002\tfalls-off\twhy\n' > "$W/ret_all.tsv"
python3 -I "$ROOT/tools/vita/returncheck.py" --stderr "$W/ret.err" --allow "$W/ret_all.tsv" > "$W/ret.log" ||
  { echo "selftest: returncheck failed listed hits" >&2; cat "$W/ret.log" >&2; exit 1; }
tail -n 1 "$W/ret.log"
# elf-drafts: the EE interpreter tools/host/draftcheck.py checks the main ELF's drafts in (hand-made words, no game data)
python3 -I "$ROOT/tests/host/eeinterp_test.py" || exit 1
python3 -I "$ROOT/tools/host/overreads_test.py" || exit 1
# #530: the VPK build's limit on the program's static memory
python3 -I "$ROOT/tests/host/staticmem_test.py" > "$W/staticmem.log" || { cat "$W/staticmem.log" >&2; exit 1; }
tail -n 1 "$W/staticmem.log"
# #509: the vitaGL backend's audit (scripts/audit_vitagl_backend.py) on made-up input, then on the port's own sources: every
# recorder operation has its case and no file calls GXM directly but where the script allows it (no Vita toolchain needed)
python3 -I "$ROOT/tests/host/vitagl_audit_test.py" 2> "$W/vglaudit.log" || { cat "$W/vglaudit.log" >&2; exit 1; }
echo "vitagl_audit_test: PASS"
python3 -I "$ROOT/scripts/audit_vitagl_backend.py" --source-only
# #407 (host/null/room.c, config.txt goal=, docs/autopilot-routes.md "Each route's goal"): a test route's goal, by room.c
# itself over made-up runs; then room.c with one rule broken, which must fail it each time.
ROUTEGOALCC=(-std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${ROUTEGOALCC[@]}" -o "$W/routegoal_test" "$ROOT/tests/host/routegoal_test.c" "$ROOT/host/null/room.c"
"$W/routegoal_test" > "$W/routegoal.log" 2>&1 || { cat "$W/routegoal.log"; exit 1; }
tail -n 1 "$W/routegoal.log"
# the mutants: NAME|sed expression on room.c (each must change exactly one line)
ROUTEGOAL_MUT=('a miss passes at the stop|s/^    return n > 0;/    return 0;/'
               'a miss called met|s/n ? "missed" : "met"/"met"/'
               'only the first missed place named|s/^        if (g->met) continue;/        if (g->met || n) continue;/'
               'at the stop only the first place looked at|/^int kh1_room_goal_stop/,/^}/s/i < goal_n/i < 1/'
               'in the run only the first place looked at|/^static void goal_at/,/^}/s/i < goal_n/i < 1/'
               'coming late passes|s/ if (g->in <= g->from && f > g->to)/ if (f > g->to)/'
               'a frame late passes|s/g->in <= g->from && /g->in <= g->from + 1 \&\& /'
               'leaving early passes|s/ if (g->in <= g->from && f > g->to)/ if (g->in <= g->from)/'
               'a frame early away passes|s/ && f > g->to)/ \&\& f >= g->to)/'
               'every stay said|s/^            if (!g->in) printf/            printf/'
               'the first stay kept|s/^            g->in = f;/            if (!g->in) g->in = f;/'
               'a room change ends no stay|s/^        goal_at(-1, -1, goal_alive);/        ;/'
               'the last stay not ended by the stop|s/^    goal_at(-1, -1, goal_alive + 1);/    ;/'
               'a hang in the room passes|s/^    goal_at(-1, -1, goal_alive + 1);/    goal_at(-1, -1, (u32)kh1_host_frame());/'
               "there only while the facts' lines last|s/^    goal_at(D_002BC128, /    if (fact_ok()) goal_at(D_002BC128, /"
               'there without the player|s/^        goal_at(-1, -1, goal_alive);/        goal_at(D_002BC128, D_002BC130, goal_alive);/'
               'the flight not heard|s/^    goal_at(GOAL_FLIGHT, 0, goal_alive);/    ;/'
               'a goal that cannot be read passes|s/^    if (goal_n < 0) {/    if (0) {/'
               'and is not said at once|s/^    if (goal_n < 0) goal_unread();/    ;/'
               "more after a place's end|s/^        if (\*p++ != ';') return -1;/        if (*p++ != ';') return n + 1;/"
               'a range backwards|s/ || g->to < g->from) return -1;/) return -1;/'
               'ten digits|s/^    return n > 0 && n < 10;/    return n > 0;/'
               'a ninth place cut|s/^    return -1; \/\* more than GOALS/    return GOALS; \/* more than GOALS/'
               'something said without the key|s/^    if (!goal_n) return 0;/    ;/')
for k in $(breaks ${#ROUTEGOAL_MUT[@]}); do
  m=${ROUTEGOAL_MUT[$((k - 1))]}
  sed "${m#*|}" "$ROOT/host/null/room.c" > "$W/room_mut.c"
  [ "$(diff "$ROOT/host/null/room.c" "$W/room_mut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: routegoal mutant ${m%%|*} no longer applies to host/null/room.c" >&2; exit 1; }
  gcc "${ROUTEGOALCC[@]}" -o "$W/routegoal_mut" "$ROOT/tests/host/routegoal_test.c" "$W/room_mut.c"
  if "$W/routegoal_mut" > "$W/routegoal_mut.log" 2>&1; then
    echo "routegoal_test: mutant ${m%%|*} not caught" >&2; exit 1
  fi
done
echo "routegoal_test: the mutants caught ($(breaks ${#ROUTEGOAL_MUT[@]} | wc -w | tr -d ' ') of ${#ROUTEGOAL_MUT[@]})"
# autopilot/config.json: a route that feeds a benchmark scene has one goal=, one of its places is asked for all through the
# scene's frames, and a run that is there meets it (routegoal_test --routes); then the last scene's route with one break
cat > "$W/routegoals.py" <<'EOF'
import json, re, sys
c = json.load(open(sys.argv[1]))
last = c["benchmark"][-1]
keys = next(r["config"] for r in c["routes"] if r["name"] == last["route"])
def sub(old, new): keys[:] = [re.sub(old, new, k) for k in keys]
if len(sys.argv) > 2:
    {"no goal": lambda: sub("^goal=.*", "snd=0"), "a misspelt key": lambda: sub("^goal=", "gaol="),
     "a misspelt place": lambda: sub("^goal=", "goal=x"), "a space": lambda: sub("@", " @"),
     "a second goal": lambda: keys.append("goal=1,1"), "a scene that starts before it": lambda: last.update(min_frame=1),
     "a scene that ends after it": lambda: last.update(max_frame=10**6),
     "a run that stops in it": lambda: sub("^frames=.*", f"frames={last['max_frame']}")}[sys.argv[2]]()
goals = {r["name"]: [k[5:] for k in r["config"] if k.startswith("goal=")] for r in c["routes"]}
bad = [f"route {r}: {len(g)} goal= lines" for r, g in goals.items() if len(g) > 1]
for b in c["benchmark"]:
    spans = [(int(x), int(y)) for g in goals[b["route"]] for x, y in re.findall(r"@(\d+)-(\d+)(?=;|$)", g)]
    if not any(x <= b["min_frame"] and b["max_frame"] <= y for x, y in spans):
        bad.append(f"route {b['route']}: no goal= covers {b['name']}, frames {b['min_frame']} to {b['max_frame']}")
for r in c["routes"]:
    for g in goals[r["name"]]:
        print(r["name"], next(k[7:] for k in r["config"] if k.startswith("frames=")), g)
sys.exit("autopilot/config.json: " + "; ".join(bad) if bad else 0)
EOF
routegoals() { python3 -I "$W/routegoals.py" "$ROOT/autopilot/config.json" "$@" > "$W/routegoals.txt" && "$W/routegoal_test" --routes < "$W/routegoals.txt"; }
routegoals > "$W/routegoals.log" 2>&1 || { cat "$W/routegoals.log"; exit 1; }
tail -n 1 "$W/routegoals.log"
for m in 'no goal' 'a misspelt key' 'a misspelt place' 'a space' 'a second goal' 'a scene that starts before it' \
         'a scene that ends after it' 'a run that stops in it'; do
  if routegoals "$m" > "$W/routegoals_break.log" 2>&1 ||
     ! grep -Eq '^(autopilot/config.json|routegoal_test): route ' "$W/routegoals_break.log"; then
    echo "routegoal_test: autopilot/config.json with $m not caught" >&2; cat "$W/routegoals_break.log" >&2; exit 1
  fi
done
# and the runner's fail line (tools/vita/hw.game) takes a missed goal's line, not the others
ROUTEGOAL_RE=$(bash -c '. "$1" && printf %s "$HW_FAIL_RE"' - "$ROOT/tools/vita/hw.game")
"$W/routegoal_test" --run 'flight@7200-8100' '2530>8,7 2598+' 9000 > "$W/routegoal_missed.log"
"$W/routegoal_test" --run 'flihgt' '' 9000 > "$W/routegoal_unread.log"
"$W/routegoal_test" --run 'flight@7200-8100' '2530>8,7 2598+ 7107!' 9000 > "$W/routegoal_met.log"
if ! grep -Eq "$ROUTEGOAL_RE" "$W/routegoal_missed.log" || ! grep -Eq "$ROUTEGOAL_RE" "$W/routegoal_unread.log" ||
   ! grep -q '^kh1-goal: met' "$W/routegoal_met.log" || grep -Eq "$ROUTEGOAL_RE" "$W/routegoal_met.log"; then
  echo "selftest: hw.game's HW_FAIL_RE does not tell a missed goal's line from a met one's" >&2; exit 1
fi
# The host's DMA chain walk (host/null/dmawalk.c) on made-up chains, when gcc -m32 works.
# #194 (#182, host/null/pipes.c snap_texels, config snapchunk=): the GPU thread's texel copy in reused chunks
# against the one buffer, on a ~48 MiB cache with room loads and a 3 MiB allocation cap. Built 32-bit like the
# Vita when gcc -m32 links, else natively (macOS: pipes.c's weak references left to run time).
SNAPCC=(); echo 'int main(void) { return 0; }' > "$W/snapm32.c"
M32=0; gcc -m32 -o "$W/snapm32" "$W/snapm32.c" 2> /dev/null && { SNAPCC=(-m32 -malign-double); M32=1; }
# macOS's ld64 leaves pipes.c's weak references to run time (-undefined dynamic_lookup).  #420: on Linux no test leaves
# a name unresolved (no --unresolved-symbols=ignore-all): each defines or stubs what it links, so a name a linked file
# starts to need fails the link (make test-linux-link) instead of the run (a 32-bit PIE's R_386_NONE, #416)
[[ "$(uname -s)" == Darwin ]] && SNAPCC+=(-Wl,-undefined,dynamic_lookup)
# #497 (vitagl.c pendhi): the bits a T8H / T4H upload's block writes into a target, by vitagl.c's own pend_write; #543:
# what a copy between such rectangles moves, by its blit_map
awk '/PENDHI-TEST-BEGIN/ { on = 1; next } /PENDHI-TEST-END/ { on = 0 } on
     /^static u8 a8\[256\];/ { p = 1 } /^\/\* 2026-11-14 \(config pendsame=/ { p = 0 } p' \
    "$ROOT/host/vita/vitagl.c" > "$W/pendhi_inc.h"
gcc ${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$W" -I"$ROOT/include" -I"$ROOT/host/include" \
    -o "$W/pendhi_test" "$ROOT/tests/host/pendhi_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/texfmt.c" \
    "$ROOT/host/port/blend.c"
"$W/pendhi_test" > "$W/pendhi.log" || { cat "$W/pendhi.log"; exit 1; }
tail -n 1 "$W/pendhi.log"
# #520 (vitagl.c pkpart, pendkeep, pkmemo, pendgpu): vitagl.c's own pending blocks over a small GPU that runs behind the
# CPU: random frames with blocks uploaded in part, every scene's picture against one with no delay and no copies
awk '/^extern int kh1_vita_pendlazy;/ { p = 1 } /^\/\* 2026-11-13 \(config pendlazy=; 2026-11-14/ { p = 0 } p' \
    "$ROOT/host/vita/vitagl.c" > "$W/pkpart_inc.h"
gcc ${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$W" -I"$ROOT/include" -I"$ROOT/host/include" \
    -o "$W/pkpart_test" "$ROOT/tests/host/pkpart_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/texfmt.c" \
    "$ROOT/host/port/blend.c"
"$W/pkpart_test" > "$W/pkpart.log" || { cat "$W/pkpart.log"; exit 1; }
tail -n 1 "$W/pkpart.log"
gcc ${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
    -I"$ROOT/host/null" -o "$W/snapchunk_test" \
    "$ROOT/tests/host/snapchunk_test.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
    "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
    "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
    "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
    "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
    "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" \
    "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
    "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
"$W/snapchunk_test" > "$W/snapchunk.log" || { cat "$W/snapchunk.log"; exit 1; }
tail -n 1 "$W/snapchunk.log"
# #527 (host/port/cmdbuf.c kh1_cmd_tri_area / fill_frame, config fillstat= / gsfill=): the area of the GS path's triangles
# inside the target they draw into, on made-up triangles and on a recorded scene of known size.  Built as snapchunk_test
# is (32-bit when gcc -m32 links, else natively); the test includes cmdbuf.c, so the mutants are other copies of it
FILLAREACC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/host/port" -I"$ROOT/include"
    -I"$ROOT/host/include" -I"$ROOT/host/null" "$ROOT/tests/host/fillarea_test.c" "$ROOT/host/null/gsregs.c"
    "$ROOT/host/null/gsmem.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c"
    "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c"
    "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c"
    "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c"
    "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c"
    "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c"
    "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c")
gcc "${FILLAREACC[@]}" -o "$W/fillarea_test"
"$W/fillarea_test" > "$W/fillarea.log" || { grep fillarea_test "$W/fillarea.log"; exit 1; }
tail -n 1 "$W/fillarea.log"
# the mutants: NAME|sed expression on cmdbuf.c (each must change exactly one line)
FILLAREA_MUT=('no clip|s/^    for (e = 0; e < 4; e++) {.*/    for (e = 0; e < 0; e++) {/'
              'a fixed 678 wide|s/^    lim\[2\] = (f32)(x1 - x0);/    lim[2] = 678.0f;/'
              'a NaN corner taken|s/^    return (w \& 0x7FFFFFFFu) >= 0x49800000u;/    return 0;/'
              'counted twice|s/^        o->px += px;/        o->px += px + px;/'
              'the parts of a K pixel lost|s/^    \*rem = (f32)(t - k);/    *rem = 0;/')
for m in "${FILLAREA_MUT[@]}"; do
  sed "${m#*|}" "$ROOT/host/port/cmdbuf.c" > "$W/fillarea_cmdbuf.c"
  [ "$(diff "$ROOT/host/port/cmdbuf.c" "$W/fillarea_cmdbuf.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: fillarea mutant ${m%%|*} no longer applies to host/port/cmdbuf.c" >&2; exit 1; }
  gcc "${FILLAREACC[@]}" -DCMDBUF_C="\"$W/fillarea_cmdbuf.c\"" -o "$W/fillarea_mut"
  if "$W/fillarea_mut" > "$W/fillarea_mut.log"; then echo "fillarea_test: mutant ${m%%|*} not caught" >&2; exit 1; fi
done
echo "fillarea_test: the mutants caught (${#FILLAREA_MUT[@]} of ${#FILLAREA_MUT[@]})"
# #195 / #202 (host/null/pipes.c snap_give_up / snap_try / snap_tried, config snapchunk=): the return to the GPU
# thread's copies after a failed copy (one forced failure back KH1_SNAP_RETRY frames later with lz_off's switches
# restored, the retry gap doubling while tries fail, snapback=0 never trying, a real failure under a 3 MiB heap
# cap, and the frames' texels hashed as KH1_HOST_SUBHASH does, the same with and without failures).  Built as
# snapchunk_test is, with the same sources.  #221: host/null/main.c's KH1_HOST_SNAPBACK block, cut from main.c here
# (its `if` line to the first `}` at the same indent), runs in the test's (6): unset / =1 back once, =0 never tries.
awk '/if \(getenv\("KH1_HOST_SNAPBACK"\)\)/ { on = 1; ind = $0; sub(/[^ ].*/, "", ind) }
     on { print } on && $0 == ind "}" { exit }' "$ROOT/host/null/main.c" > "$W/snapback_env.h"
if ! grep -q 'kh1_pipes_snapback = ' "$W/snapback_env.h" || [[ "$(tail -n 1 "$W/snapback_env.h")" != *"}" ]]; then
  echo "selftest: no KH1_HOST_SNAPBACK block found in host/null/main.c" >&2; cat "$W/snapback_env.h" >&2; exit 1
fi
gcc ${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
    -I"$ROOT/host/null" -DKH1_SNAPBACK_ENV="\"$W/snapback_env.h\"" -o "$W/snapback_test" \
    "$ROOT/tests/host/snapback_test.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
    "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
    "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
    "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
    "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
    "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" \
    "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
    "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
"$W/snapback_test" > "$W/snapback.log" || { cat "$W/snapback.log"; exit 1; }
[[ "$(grep -c '^6: KH1_HOST_SNAPBACK=' "$W/snapback.log")" == 3 ]] ||
  { echo "selftest: snapback_test ran no KH1_HOST_SNAPBACK cases" >&2; cat "$W/snapback.log" >&2; exit 1; }
grep '^6: ' "$W/snapback.log"
tail -n 1 "$W/snapback.log"
# #352 (#329, host/null/gsmem.c's snapoff paths, config snapoff=): the frame copy taken only where it is read, on
# 3,000 random frame ops with one copy and with snap2 (wanted pages current, a left-out page's read counted and
# learnt, snapoff=0 copying every page).  Built as snapchunk_test is (32-bit when gcc -m32 links, else natively),
# then against copies of gsmem.c with one rule broken each; every broken copy must fail it.
SNAPOFFCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include"
  -I"$ROOT/host/null")
gcc "${SNAPOFFCC[@]}" -o "$W/snapoff_test" "$ROOT/tests/host/snapoff_test.c" "$ROOT/host/null/gsmem.c"
"$W/snapoff_test" > "$W/snapoff.log" || { cat "$W/snapoff.log"; exit 1; }
tail -n 1 "$W/snapoff.log"
# the mutants: NAME|sed expression on gsmem.c (each must change exactly one line)
SNAPOFF_MUT=(
  'need-ignores-stores|s/if (snap_wanted(p) \&\& (dirty_pg\[p\] || snap_pend/if (snap_wanted(p) \&\& (snap_pend/'
  'stale-not-learnt|/^        kh1_gsmem_snap_stale++;$/{n;s/^        snap_want\[p\] = 1;$/        ;/;}'
  'take-skips-wanted|s/want\[p\] = full || snap_wanted(p);/want[p] = full;/'
  'age-ignores-read-copy|s/(kh1_gsmem_snapage == 1 \&\& snap_leftb\[snap_r\]\[p\]))) return 1;/0)) return 1;/'
  'ver-stands-changed|s/if (n || !kh1_gsmem_snapver || !snap_verb\[k\]\[p\]) return snap_takes;/if (!kh1_gsmem_snapver || !snap_verb[k][p]) return snap_takes;/'
  'age-misses-frame|s/snap_wtk\[p\] \&\& snap_wtk\[p\] >= snap_takes);/snap_wtk[p] \&\& snap_wtk[p] > snap_takes);/'
  'snapoff0-leaves-out|s/int full = 0, off = kh1_gsmem_snapoff;/int full = 0, off = 1;/'
  'snapblk-ignores-id|s/if (c\[b\]\[2\] \&\& c\[b\]\[0\] == id\[0\] \&\& c\[b\]\[1\] == id\[1\] \&\& c\[b\]\[2\] == id\[2\])/if (c[b][2])/'
)
for m in "${SNAPOFF_MUT[@]}"; do
  sed "${m#*|}" "$ROOT/host/null/gsmem.c" > "$W/gsmem_mut.c"
  [ "$(diff "$ROOT/host/null/gsmem.c" "$W/gsmem_mut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: snapoff mutant ${m%%|*} no longer applies to host/null/gsmem.c" >&2; exit 1; }
  gcc "${SNAPOFFCC[@]}" -o "$W/snapoff_mut" "$ROOT/tests/host/snapoff_test.c" "$W/gsmem_mut.c"
  if "$W/snapoff_mut" > "$W/snapoff_mut.log"; then echo "snapoff_test: mutant ${m%%|*} not caught" >&2; exit 1; fi
done
echo "snapoff_test: the mutants caught (${#SNAPOFF_MUT[@]} of ${#SNAPOFF_MUT[@]})"
# #513 (host/null/pipes.c, config snapbits=): whether an upload lies in a target's pages, by a bit map of them, by their
# bytes and by the check mode of both, against a model of its own while targets are added and grow; the check mode with
# the frame op on a thread of its own.  Built as snapchunk_test is, with the same sources, then with copies of pipes.c
# whose bit map misses an update: the check mode must report each.
SNAPBITS=("$ROOT/tests/host/snapbits_test.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c"
  "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c"
  "$ROOT"/host/port/{canvas,batch,vertex,target,drawstate,blend,atest,depth,sampler,texfmt,texfunc,primasm,ring}.c
  "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c"
  "$ROOT"/host/port/{cmdbuf,drawstat,palcache,texcache,shadergen,gxmrec,natdraw}.c)
SNAPBITSCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -pthread -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${SNAPBITSCC[@]}" -I"$ROOT/host/null" -o "$W/snapbits_test" "${SNAPBITS[@]}"
"$W/snapbits_test" > "$W/snapbits.log" || { cat "$W/snapbits.log"; exit 1; }
tail -n 1 "$W/snapbits.log"
# the mutants: NAME|sed expression on pipes.c (each must change exactly one line)
SNAPBITS_MUT=(
  'word-once|s/^        if (!n) continue;$/        if (!n || snap_tbit[i]) continue;/'
  'last-word|s/^    for (i = 0; i < 16; i++) {$/    for (i = 0; i < 15; i++) {/'
  'end-page|s/(1u << (n \& 31)) - 1);$/((1u << (n \& 31)) - 1) >> 1);/'
  'one-word|s/for (q = f; q < n; q = (q | 31) + 1) \/\* #513/for (q = f; q < n; q = 512) \/* #513/'
  'targets-first|/^static void snap_targets(void) {$/,/^}$/s/^    for (i = 0; i < rec->ntgt \&\& i < KH1_CMD_TARGETS; i++) {$/    for (i = 0; i < rec->ntgt \&\& i < KH1_CMD_TARGETS; i++) { if (i > 8 \&\& chk) { f = rec->tgt[i] >> 8 \& 0xFFF; for (q = f; q < f + rec->tpages[i] \&\& q < 512; q++) snap_tpg[q] = 1; continue; }/'
)
mkdir -p "$W/snapbits_mut"
for m in "${SNAPBITS_MUT[@]}"; do
  sed "${m#*|}" "$ROOT/host/null/pipes.c" > "$W/snapbits_mut/pipes.c"
  [ "$(diff "$ROOT/host/null/pipes.c" "$W/snapbits_mut/pipes.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: snapbits mutant ${m%%|*} no longer applies to host/null/pipes.c" >&2; exit 1; }
  gcc "${SNAPBITSCC[@]}" -I"$W/snapbits_mut" -I"$ROOT/host/null" -o "$W/snapbits_mutant" "${SNAPBITS[@]}"
  "$W/snapbits_mutant" mut > "$W/snapbits_mut.log" ||
    { echo "snapbits_test: mutant ${m%%|*} not caught by the check mode" >&2; exit 1; }
done
echo "snapbits_test: the check mode caught the mutants (${#SNAPBITS_MUT[@]} of ${#SNAPBITS_MUT[@]})"
# 2026-12-11 (docs/ard-align.md, include/platform/ovl.h PlatArdAlign): the game's func_00132790 on an area set whose room
# table (and fallback block) a fan patch left 2 bytes off their alignment, as the Olympus Coliseum's he02.ard on a
# user's English disc: the same list as from the aligned file, parsed from aligned copies (none for the aligned one).
# 32-bit pointers: with gcc -m32 (skipped natively on 64 bits); on ARM under qemu-arm too, where ardalign=0 must take
# the Vita's fault (a SIGBUS at the table's ldrd)
ardalign_build() { # CC... -> "$W/ardalign_$1"
  local k=$1; shift
  "$@" -std=gnu89 -w -fno-strict-aliasing -fno-pic -fno-stack-protector -fno-aggressive-loop-optimizations -DKH1_HOST \
    -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/src" -c "$ROOT/src/obj/roomobj.nostrict.c" -o "$W/ardalign_ro_$k.o"
  "$@" -std=gnu99 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -c "$ROOT/host/port/ovl.c" -o "$W/ardalign_ovl_$k.o"
  "$@" -std=gnu99 -Wall -Wextra -Werror -o "$W/ardalign_$k" "$ROOT/tests/host/ardalign_test.c" "$W/ardalign_ro_$k.o" \
    "$W/ardalign_ovl_$k.o"
}
if [ "$M32" = 1 ]; then # SNAPCC alone is not enough: on macOS it holds the link flag
  ardalign_build x86 gcc -m32 -malign-double -O1 -no-pie
  "$W/ardalign_x86" > "$W/ardalign.log" || { cat "$W/ardalign.log"; exit 1; }
  tail -n 1 "$W/ardalign.log"
else
  echo "selftest: no gcc -m32, ardalign_test skipped (its parse keeps 32-bit pointers)"
fi
if arm_ok "ardalign_test (ARM)"; then
  ardalign_build arm arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -mthumb -static
  qemu-arm "$W/ardalign_arm" > "$W/ardalign_arm.log" || { cat "$W/ardalign_arm.log"; exit 1; }
  tail -n 1 "$W/ardalign_arm.log"
  qemu-arm "$W/ardalign_arm" --raw > "$W/ardalign_raw.log" 2>&1 && ar=0 || ar=$?
  if [ "$ar" -le 128 ]; then
    echo "ardalign_test (ARM): ardalign=0 parsed the shifted table without the fault (exit $ar)" >&2
    cat "$W/ardalign_raw.log"; exit 1
  fi
  echo "ardalign_test (ARM): ardalign=0 takes the fault, as on the Vita"
fi
# #569 (docs/missing-limbs.md): the skeleton's pass (host/ovr/ik.c) and the game's own C it replaces, on made-up
# skeletons: an aim bone's fourth translation word, which no code writes, gives the matrices a 0 gives when it reads as
# an infinity or a NaN; the guard's switch, count, records and test key.  The game passes pointers as s32: with
# gcc -m32, else (macOS) as x86_64 with the image below 2 GB when such a program runs here; on ARM, the products' NEON
# forms, under qemu-arm too
aimbone_objs() { # NAME CC...: what the test links besides ik.c, which it includes -> "$W"/aimbone_NAME_*.o
  local k=$1 f; shift
  local cc=("$@" "${AIMBONEF[@]}" -c)
  "${cc[@]}" -Dfunc_001636d0=kh1c_func_001636d0 -o "$W/aimbone_${k}_draft.o" \
    "$ROOT/nonmatchings/session23-match/s23m3__001636d0_394w_b2.c"
  "${cc[@]}" -Dfunc_00162848=kh1c_func_00162848 -Dfunc_00162cd0=kh1c_func_00162cd0 -o "$W/aimbone_${k}_hand.o" \
    "$ROOT/src/hand/vu0.c"
  for f in src/model/mtxutil.nostrict host/port/libvu0 host/port/vu0 host/ovr/skel host/ovr/ovr; do
    "${cc[@]}" -o "$W/aimbone_${k}_$(basename "$f").o" "$ROOT/$f.c"
  done
}
AIMBONEF=(-std=gnu89 -w -ffp-contract=off -fno-strict-aliasing -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
AIMBONECC=() AIMBONELD=()
if [ "$M32" = 1 ]; then AIMBONECC=(gcc -m32 -malign-double -msse2 -mfpmath=sse -O1)
elif [[ "$(uname -s)" == Darwin ]]; then
  AIMBONELD=(-Wl,-pagezero_size,0x1000 -Wl,-image_base,0x10000000 -Wl,-no_pie)
  if gcc -arch x86_64 "${AIMBONELD[@]}" -o "$W/aimbone_probe" "$W/snapm32.c" 2> /dev/null; then
    r=0; within 20 /dev/null "$W/aimbone_probe" || r=$?
    case $r in
      0) AIMBONECC=(gcc -arch x86_64 -O1) ;;
      124) echo "selftest: no Intel program starts on this Mac now (Rosetta hangs until the Mac restarts)" ;;
    esac
  fi
fi
if [ ${#AIMBONECC[@]} -gt 0 ]; then
  aimbone_objs x86 "${AIMBONECC[@]}"
  AIMBONECC+=("${AIMBONEF[@]}" "$ROOT/tests/host/aimbone_test.c" "$W"/aimbone_x86_*.o ${AIMBONELD[@]+"${AIMBONELD[@]}"} -pthread -lm)
  "${AIMBONECC[@]}" -o "$W/aimbone_test"
  within 600 "$W/aimbone.log" "$W/aimbone_test" || { r=$?; cat "$W/aimbone.log"; echo "aimbone_test: exit $r" >&2; exit 1; }
  tail -n 1 "$W/aimbone.log"
  # the mutants: NAME|sed expression on ik.c (each must change exactly one line; the quick set takes the first and last)
  AIMBONE_MUT=('no guard|s/^    if (kh1_ovr_aimfix) ik_aim_words(o, an);/    ;/'
               'an infinity let through|s/^        if ((w \& 0x7F800000u) == 0x7F800000u) ik_aim_zero/        if ((w \& 0x7FFFFFFFu) > 0x7F800000u) ik_aim_zero/'
               'a NaN let through|s/^        if ((w \& 0x7F800000u) == 0x7F800000u) ik_aim_zero/        if ((w \& 0x7FFFFFFFu) == 0x7F800000u) ik_aim_zero/'
               'finite words too|s/^        if ((w \& 0x7F800000u) == 0x7F800000u) ik_aim_zero/        if (w) ik_aim_zero/'
               'bones placed by a joint too|s/^#define IK_AIM 0x14EFF803u/#define IK_AIM 0x04600003u/'
               "not before the game's C|s/^    if (kh1_ovr_aimfix) ik_aim_words/    if (kh1_ovr_aimfix \&\& OVR_ON(OVR_IK)) ik_aim_words/"
               'not in the check mode|s/^    if (kh1_ovr_aimfix) ik_aim_words/    if (kh1_ovr_aimfix \&\& !ik_check) ik_aim_words/'
               'aimbad= every frame|s/^    o->mark = 1;/    ;/'
               'a mark outside the slots|s/ >= IK_SLOTS \* sizeof(IkObj) || o->mark) return;/ >= IK_SLOTS * sizeof(IkObj) \&\& o->mark) return;/'
               'the wrong class of bone|s/^        if ((fl\[i\] \& IK_AIM) != 1u) continue;/        if ((fl[i] \& IK_AIM) != 2u) continue;/'
               'one bit of a joint number not looked at|s/^#define IK_AIM 0x14EFF803u/#define IK_AIM 0x14EEF803u/'
               'off by default|s/^int kh1_ovr_aimfix = 1;/int kh1_ovr_aimfix = 0;/')
  for k in $(breaks ${#AIMBONE_MUT[@]}); do
    m=${AIMBONE_MUT[k - 1]}
    sed "${m#*|}" "$ROOT/host/ovr/ik.c" > "$W/aimbone_ik.c"
    [ "$(diff "$ROOT/host/ovr/ik.c" "$W/aimbone_ik.c" | grep -c '^>')" = 1 ] ||
      { echo "selftest: aimbone mutant ${m%%|*} no longer applies to host/ovr/ik.c" >&2; exit 1; }
    "${AIMBONECC[@]}" -DIK_C="\"$W/aimbone_ik.c\"" -I"$ROOT/host/ovr" -o "$W/aimbone_mut"
    r=0; within 600 "$W/aimbone_mut.log" "$W/aimbone_mut" || r=$?
    case $r in
      0) echo "aimbone_test: mutant ${m%%|*} not caught" >&2; exit 1 ;;
      124) echo "aimbone_test: mutant ${m%%|*} did not end" >&2; exit 1 ;;
    esac
  done
  echo "aimbone_test: the mutants caught ($(breaks ${#AIMBONE_MUT[@]} | wc -w | tr -d ' ') of ${#AIMBONE_MUT[@]} tried)"
else
  echo "selftest: no gcc -m32, aimbone_test skipped (the game's pointers are 32 bits)"
fi
if arm_ok "aimbone_test (ARM)"; then
  AIMBONECC=(arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard)
  aimbone_objs arm "${AIMBONECC[@]}"
  "${AIMBONECC[@]}" "${AIMBONEF[@]}" -static -o "$W/aimbone_arm" "$ROOT/tests/host/aimbone_test.c" \
    "$W"/aimbone_arm_*.o -pthread -lm
  qemu-arm "$W/aimbone_arm" > "$W/aimbone_arm.log" || { cat "$W/aimbone_arm.log"; exit 1; }
  echo "$(tail -n 1 "$W/aimbone_arm.log") (ARM)"
fi
# 2026-12-11 (docs/disc-support.md): host/port/lang.c's loader of the disc's own data on a made-up disc (its retargeted
# slot case needs 32-bit pointers: gcc -m32 when it links), and host/port/ovl.c's native overlay C by the code hash
DISCCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu99 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${DISCCC[@]}" -DKH1_DISCMAP -I"$ROOT/tests/host/discload" -o "$W/discload_test" "$ROOT/tests/host/discload_test.c" \
  "$ROOT/host/port/lang.c" "$ROOT/host/port/ovl.c"
"$W/discload_test" > "$W/discload.log" || { cat "$W/discload.log"; exit 1; }
tail -n 1 "$W/discload.log"
gcc "${DISCCC[@]}" -o "$W/ovlcode_test" "$ROOT/tests/host/ovlcode_test.c" "$ROOT/host/port/ovl.c"
"$W/ovlcode_test" > "$W/ovlcode.log" || { cat "$W/ovlcode.log"; exit 1; }
tail -n 1 "$W/ovlcode.log"
# #339 (#332, host/port/sceneskip.c's vm_lib_fix / lib_call): the script library's entry 763.  Opcode 24 replaced by
# the constructor, 5 / 762 to the game's dispatcher, 763 to func_001dca88, 900 / -1 logged with the VM stopped (bit 8)
# and 4.  Built as snapchunk_test is (32-bit when gcc -m32 links, else natively), with sceneskip.c alone; then against
# a copy of sceneskip.c that sends 763 to the game's dispatcher, which must fail it.
LIB763CC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${LIB763CC[@]}" -o "$W/lib763_test" "$ROOT/tests/host/lib763_test.c" "$ROOT/host/port/sceneskip.c"
"$W/lib763_test" > "$W/lib763.log" || { cat "$W/lib763.log"; exit 1; }
tail -n 1 "$W/lib763.log"
sed 's/if ((u32)k < VM_LIB_N) return func_001dcad0/if ((u32)k <= VM_LIB_N) return func_001dcad0/' \
  "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_mut.c"
[ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_mut.c" | grep -c '^>')" = 1 ] ||
  { echo "selftest: lib763 mutant no longer applies to host/port/sceneskip.c" >&2; exit 1; }
gcc "${LIB763CC[@]}" -o "$W/lib763_mut" "$ROOT/tests/host/lib763_test.c" "$W/sceneskip_mut.c"
if "$W/lib763_mut" > "$W/lib763_mut.log"; then echo "lib763_test: mutant 763-to-dispatcher not caught" >&2; exit 1; fi
echo "lib763_test: the mutant caught (763 sent to the game's dispatcher)"
# The skip run's guard (host/port/sceneskip.c, config skipguard=, docs/skip-run-stalls.md; Vita 0.8.295's Destiny
# Islands freeze): the name entry (lib 392) lifts a skip run and keeps START from starting one, a skip run whose VMs do
# not move for skipstall= frames (120) is lifted, skipguard=0 leaves both alone.  Built as snapchunk_test is (32-bit when gcc -m32
# links, else natively), with sceneskip.c alone; then against a copy of sceneskip.c with the guard off by default, which
# must fail it.
SKIPGUARDCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${SKIPGUARDCC[@]}" -o "$W/skipguard_test" "$ROOT/tests/host/skipguard_test.c" "$ROOT/host/port/sceneskip.c"
"$W/skipguard_test" > "$W/skipguard.log" || { grep -v '^kh1-skip' "$W/skipguard.log"; exit 1; }
tail -n 1 "$W/skipguard.log"
sed 's/^int kh1_skip_guard = 1;/int kh1_skip_guard = 0;/' "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_sgmut.c"
[ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_sgmut.c" | grep -c '^>')" = 1 ] ||
  { echo "selftest: skipguard mutant no longer applies to host/port/sceneskip.c" >&2; exit 1; }
gcc "${SKIPGUARDCC[@]}" -o "$W/skipguard_mut" "$ROOT/tests/host/skipguard_test.c" "$W/sceneskip_sgmut.c"
if "$W/skipguard_mut" > "$W/skipguard_mut.log" 2>&1; then echo "skipguard_test: mutant guard-off not caught" >&2; exit 1; fi
echo "skipguard_test: the mutant caught (the guard off by default)"
# issue 521 (skipsnd=): library 409's stop of the event's sounds in a skip run.  Four mutants: the rule off by default,
# used in a played event too, stopping every bank's sounds (-100), and leaving the voice clip.  Issue 524 (the voice
# playing at the START, stopped there): five more: not stopped at the START, not looked for again in the skip run (a
# clip the driver reports late, a lost stop), objects' voices that start in the skip run cut too, those of the START
# left, and voices still stopped once the skip run is over or lifted.
SKIPSND_MUT=('s/^int kh1_skip_snd = 1;/int kh1_skip_snd = 0;/'
             's/^    if (!kh1_skip_snd || !(D_0037A378 & 1) || /    if (!kh1_skip_snd || /'
             's/^    if (n) func_0011c850(SND_EVENT_BANK, -1, -1);/    if (n) func_0011c850(-100, -1, -1);/'
             's/^        func_001ed6b0(\*(const s32 \*)(p + 0x10));/        ;/'
             's/^    skip_voices(1);/    ;/'
             's/^    if (armed && (D_0037A378 & 1)) skip_voices(0);/    ;/'
             's/^        if (leave) continue;/        ;/'
             's/^        if (start) scene\[k\] = a;/        if (start) scene[k] = 0;/'
             's/^    if (armed && (D_0037A378 & 1)) skip_voices(0);/    skip_voices(0);/')
for i in "${!SKIPSND_MUT[@]}"; do
  sed "${SKIPSND_MUT[i]}" "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_ssmut.c"
  [ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_ssmut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: skipsnd mutant $i no longer applies to host/port/sceneskip.c" >&2; exit 1; }
  gcc "${SKIPGUARDCC[@]}" -o "$W/skipsnd_mut" "$ROOT/tests/host/skipguard_test.c" "$W/sceneskip_ssmut.c"
  if "$W/skipsnd_mut" > "$W/skipsnd_mut.log" 2>&1; then echo "skipguard_test: skipsnd mutant $i not caught" >&2; exit 1; fi
done
echo "skipguard_test: the ${#SKIPSND_MUT[@]} skipsnd mutants caught (409: off by default, in a played event, every bank's" \
  "sounds, no clip stopped; the START's voice: not at the START, not after it, objects' new voices, not objects', for ever)"
# issue 536 (a question in a skip run is the player's: the skip run ends there).  Nine mutants: the question not looked
# for; the lines before it ending the skip run already (library 33 not a border); a window closed before the choice taken
# for the question's; the START's windows not waited for; the question put up while the skip run's end is still to come
# (its windows' reset), or in the frame whose tasks still skip; START while it comes up skipping it; a question in an
# earlier label's window with no window; and that window's label not looked at.
ASK_MUT=('s/^        if (!choice_ahead(vm, vm->pc + 1, tpl, i != VM_LIB_OPEN)) return 0;/        return 0;/'
         's/^            if (a == VM_LIB_WINDOWS) continue;/            ;/'
         's/^                continue; \/\* this window goes before any choice \*\//                ;/'
         's/^            if (D_00389C90\[i\] \&\& \*(s32 \*)(D_00629E70 + i \* MSGWIN_SIZE + WIN_STATE) != 0) return 4;/            ;/'
         's/^    if (armed || (\&D_002BC740 \&\& D_002BC740 == 1)) return 4;/    if (\&D_002BC740 \&\& D_002BC740 == 1) return 4;/'
         's/^    if (armed || (\&D_002BC740 \&\& D_002BC740 == 1)) return 4;/    if (armed) return 4;/'
         's/^    if (kh1_skip_guard \&\& (naming_open() || question_coming())) return 0;/    if (kh1_skip_guard \&\& naming_open()) return 0;/'
         's/^    if (k == VM_LIB_MSG \&\& window_of(tpl) < 0) {/    if (0) {/'
         's/^                for (p = v->pc - 1; by < 0 \&\& p >= 2 /                for (p = v->pc - 1; 0 \&\& p >= 2 /')
for i in "${!ASK_MUT[@]}"; do
  sed "${ASK_MUT[i]}" "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_askmut.c"
  [ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_askmut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: question mutant $i no longer applies to host/port/sceneskip.c" >&2; exit 1; }
  gcc "${SKIPGUARDCC[@]}" -o "$W/ask_mut" "$ROOT/tests/host/skipguard_test.c" "$W/sceneskip_askmut.c"
  if "$W/ask_mut" > "$W/ask_mut.log" 2>&1; then echo "skipguard_test: question mutant $i not caught" >&2; exit 1; fi
done
echo "skipguard_test: the ${#ASK_MUT[@]} question mutants caught (passed over, a line before it, a closed window, the" \
  "START's windows, the reset, the tasks, START as it comes up, no window, an earlier label's)"
# 2026-12-03 (host/port/sceneskip.c's kh1_sceneskip_pad_live, config scenepause=, docs/port-menu.md): the player's
# START in a cutscene asks for the port's pause menu instead of skipping; its "skip" / "continue"; a pad script's
# skipscenes=1 START still skips at once.  Then against a copy whose live START skips at once (the old way).
gcc "${SKIPGUARDCC[@]}" -o "$W/scenepause_test" "$ROOT/tests/host/scenepause_test.c" "$ROOT/host/port/sceneskip.c"
"$W/scenepause_test" > "$W/scenepause.log" 2>&1 || { grep -v '^kh1-skip' "$W/scenepause.log"; exit 1; }
tail -n 1 "$W/scenepause.log"
sed 's/^        } else if (!live) {$/        } else if (1) {/' "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_spmut.c"
[ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_spmut.c" | grep -c '^>')" = 1 ] ||
  { echo "selftest: scenepause mutant no longer applies to host/port/sceneskip.c" >&2; exit 1; }
gcc "${SKIPGUARDCC[@]}" -o "$W/scenepause_mut" "$ROOT/tests/host/scenepause_test.c" "$W/sceneskip_spmut.c"
if "$W/scenepause_mut" > "$W/scenepause_mut.log" 2>&1; then echo "scenepause_test: mutant live-START-skips not caught" >&2; exit 1; fi
echo "scenepause_test: the mutant caught (a live START skipping at once)"
# issue 562 (skipmusic=, sndnext=; docs/skip-run-stalls.md "The music of a skipped scene"): the music a scene changes
# section by section.  skipmusic_test runs sceneskip.c and snd.c over a stand-in for the script VMs and one for the sound
# driver's two tracks, with the first Darkside's scene in the shape its scripts have; sndnext_test runs snd.c alone, with
# every call at once and in the Vita's threaded order.  Mutants of sceneskip.c: off by default; the event's end not held
# for the music's VM; a wait not hurried; another volume than the driver's; the old section left playing; used in a played
# event; a track started that nobody asked for; the end held once the skip run is lifted, or with no guard to lift it; a
# script that idles in its poll loop taken for one with a section ahead; a timed wait in that loop not followed.
SKIPMUSICCC=("${SKIPGUARDCC[@]}" -I"$ROOT/host/port")
gcc "${SKIPMUSICCC[@]}" -o "$W/skipmusic_test" "$ROOT/tests/host/skipmusic_test.c" "$ROOT/host/port/sceneskip.c" \
  "$ROOT/host/port/snd.c"
"$W/skipmusic_test" > "$W/skipmusic.log" 2>&1 || { grep '^skipmusic_test' "$W/skipmusic.log"; exit 1; }
tail -n 1 "$W/skipmusic.log"
SKIPMUSIC_MUT=('s/^int kh1_skip_music = 1;/int kh1_skip_music = 0;/'
               's/^    if (k == VM_LIB_EVENTEND \&\& music_ahead(vm)) return 4;/    ;/'
               's/^        if (r == 4) skip_music(vm);/        ;/'
               's/^    func_0011c7a8(t, v, v, 0, 0, 0);/    func_0011c7a8(t, 0x3FFF, 0x3FFF, 0, 0, 0);/'
               's/^    func_0011c7d8(!t);/    ;/'
               's/^    if (!kh1_skip_music || !(D_0037A378 \& 1) || (t \& ~1) /    if (!kh1_skip_music || (t \& ~1) /'
               's/^    if (v < 0) return;/    if (v < 0) v = 0x3000;/'
               's/^    if (!kh1_skip_music || !kh1_skip_guard || !(D_0037A378 \& 1)) return 0;/    if (!kh1_skip_music || !kh1_skip_guard) return 0;/'
               's/^    if (!kh1_skip_music || !kh1_skip_guard || /    if (!kh1_skip_music || /'
               's/^    int i, line = 0;/    int i, line = 1;/'
               's/^        if (!line \&\& op == 24 \&\& a == VM_LIB_WAIT) v.sp--;/        if (0) ;/')
for i in "${!SKIPMUSIC_MUT[@]}"; do
  sed "${SKIPMUSIC_MUT[i]}" "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_smmut.c"
  [ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_smmut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: skipmusic mutant $i no longer applies to host/port/sceneskip.c" >&2; exit 1; }
  gcc "${SKIPMUSICCC[@]}" -o "$W/skipmusic_mut" "$ROOT/tests/host/skipmusic_test.c" "$W/sceneskip_smmut.c" "$ROOT/host/port/snd.c"
  if "$W/skipmusic_mut" > "$W/skipmusic_mut.log" 2>&1; then echo "skipmusic_test: mutant $i not caught" >&2; exit 1; fi
done
echo "skipmusic_test: the ${#SKIPMUSIC_MUT[@]} mutants caught (off, the end not held, no hurry, the volume, the old section, a" \
  "played event, nobody's track, a lifted skip run, no guard, the poll loop, its wait)"
gcc "${SKIPMUSICCC[@]}" -o "$W/sndnext_test" "$ROOT/tests/host/sndnext_test.c" "$ROOT/host/port/snd.c"
"$W/sndnext_test" > "$W/sndnext.log" || { grep '^sndnext_test' "$W/sndnext.log"; exit 1; }
tail -n 1 "$W/sndnext.log"
# snd.c's mutants: off by default; no look in the tick thread / in the host's frame; a look every tick; looks once it has
# played; a look, then a question, the driver did not take read as "plays"; the answer given for ever, or never; a track's
# own commands not ending the question; the volume without the queue sent just before, without fades, or not handed on
SNDNEXT_MUT=('s/^int kh1_snd_next_seen = 1;/int kh1_snd_next_seen = 0;/'
             's/^    next_look();/    ;/'
             's/^        next_look();/        ;/'
             's/(kh1_snd_ticks \& 15)/(kh1_snd_ticks \& 0)/'
             's/^        if (!next_want\[t\] || next_heard\[t\]) continue;/        if (!next_want[t]) continue;/'
             's/ sizeof b) == 0 \&\& b\[0\])/ sizeof b) != 5 \&\& b[0])/'
             's/^    if (kh1_iop_rpc(SND_SID, num, send, ssize, recv, rsize) != 0) return;/    kh1_iop_rpc(SND_SID, num, send, ssize, recv, rsize);/'
             's/^    if (\*a) next_want\[t\] = 0;/    ;/'
             's/^    if (!\*a \&\& next_heard\[t\]) {/    if (0) {/'
             's/^        if (c\[0\] == 0xB || .* next_want\[t\] = 0;/        ;/'
             '/^s32 kh1_snd_next_owed/,/^}/s/^    drain();/    ;/'
             's/^        else if (c\[0\] == 0xE) .*/        ;/'
             's/^    track_vol\[t\] = track_vol\[!t\];/    ;/')
for i in "${!SNDNEXT_MUT[@]}"; do
  sed "${SNDNEXT_MUT[i]}" "$ROOT/host/port/snd.c" > "$W/snd_nextmut.c"
  [ "$(diff "$ROOT/host/port/snd.c" "$W/snd_nextmut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: sndnext mutant $i no longer applies to host/port/snd.c" >&2; exit 1; }
  gcc "${SKIPMUSICCC[@]}" -o "$W/sndnext_mut" "$ROOT/tests/host/sndnext_test.c" "$W/snd_nextmut.c"
  if "$W/sndnext_mut" > "$W/sndnext_mut.log" 2>&1; then echo "sndnext_test: mutant $i not caught" >&2; exit 1; fi
done
echo "sndnext_test: the ${#SNDNEXT_MUT[@]} mutants caught (off, no look on either way to run, every tick, once played, refused" \
  "calls, for ever, never, the track's own commands, the queue, fades, the hand-over)"
# issue 565 (skipai=; docs/skip-run-stalls.md "The first blow after a skipped scene"): an enemy that a scene hands back to its
# own script in a skip run stays held until the frames have their normal length again.  sceneskip.c over stand-ins for the
# script VMs, their messages to the objects and the frame's length.  Mutants: off by default; every frame taken for a long
# one (a played scene's too), and the one after the scene's end for a normal one; everyone kept, those with no script of
# their own, the friends; never sent; not forgotten when the scene holds the enemy again, or only by the same id, or every
# one with it; sent in another room; a field cleared with them still held; kept with no guard; lost when the queue is full;
# the other messages out of place; sent twice; libraries 54, 55, 347 and 470 not looked at; a START in the hand-back's own
# frame taken for a normal one; the end of the queue's 256 places not wrapped, reading and writing (the first one crashes).
gcc "${SKIPGUARDCC[@]}" -o "$W/skipai_test" "$ROOT/tests/host/skipai_test.c" "$ROOT/host/port/sceneskip.c"
"$W/skipai_test" > "$W/skipai.log" 2>&1 || { grep '^skipai_test' "$W/skipai.log"; exit 1; }
tail -n 1 "$W/skipai.log"
SKIPAI_MUT=('s/^int kh1_skip_ai = 1;/int kh1_skip_ai = 0;/'
            's/^static int long_frame(void) { .*/static int long_frame(void) { return 1; }/'
            's/^static int long_frame(void) { .*/static int long_frame(void) { return D_0037A378 \& 1; }/'
            's/^    return o \&\& ((\*(const u64 .*/    return o != 0;/'
            's/^    return o \&\& ((\*(const u64 .*48) \& 1) \&\& /    return o \&\& /'
            's/ \&\& \*(void \*const \*)(o + OBJ_REACT) == (void \*)func_00139cb8;/;/'
            's/^    if (ai_n \&\& !long_frame()) ai_release();/    ;/'
            's/^        if (m->type == VM_MSG_HOLD) ai_forget(m->x);/        ;/'
            's/^        if (func_00123488(ai_kept\[i\].id) == o) /        if (ai_kept[i].id == id) /'
            's/^        if (func_00123488(ai_kept\[i\].id) == o) /        if (o) /'
            's/^        if (ai_kept\[i\].rooms != room_changes()) continue;/        ;/'
            's/^    if ((k == VM_LIB_CLEAR || k == VM_LIB_CLEAR2) \&\& ai_n) ai_release();/    ;/'
            's/^    if (!kh1_skip_ai || !kh1_skip_guard || /    if (!kh1_skip_ai || /'
            's/^        if (func_001c4640(\&m) < 0) .*/        func_001c4640(\&m); if (0) ;/'
            's/^        if (out != i) D_006257E0\[out\] = \*m;/        ;/'
            's/^    ai_forget(id);/    ;/'
            's/^    case VM_LIB_BACK: case/    case/'
            's/ case VM_LIB_HOLD: case VM_LIB_BACK_ALL:/ case VM_LIB_BACK_ALL:/'
            's/^    case VM_LIB_HOLD_ENEMIES: case/    case/'
            's/ case VM_LIB_CLEAR: case VM_LIB_CLEAR2:/ case VM_LIB_CLEAR2:/'
            's/^static int long_frame(void) { .*/static int long_frame(void) { return D_002BC740 == 1; }/'
            's/^    for (end = D_006277E4; i != end; i = (i + 1) % 256) {/    for (end = D_006277E4; i != end; i = i + 1) {/'
            's/^        out = (out + 1) % 256;/        out = out + 1;/')
for i in "${!SKIPAI_MUT[@]}"; do
  sed "${SKIPAI_MUT[i]}" "$ROOT/host/port/sceneskip.c" > "$W/sceneskip_aimut.c"
  [ "$(diff "$ROOT/host/port/sceneskip.c" "$W/sceneskip_aimut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: skipai mutant $i no longer applies to host/port/sceneskip.c" >&2; exit 1; }
  gcc "${SKIPGUARDCC[@]}" -o "$W/skipai_mut" "$ROOT/tests/host/skipai_test.c" "$W/sceneskip_aimut.c"
  if ("$W/skipai_mut"; exit $?) > "$W/skipai_mut.log" 2>&1; then echo "skipai_test: mutant $i not caught" >&2; exit 1; fi
done
echo "skipai_test: the ${#SKIPAI_MUT[@]} mutants caught (off, played scenes, the frame after, everyone, no script, friends, never," \
  "held again, its other id, all forgotten, another room, the field cleared, no guard, a full queue, the order, twice, four of" \
  "the libraries left out, the hand-back's own frame, the queue's end on either side)"

# The skip run's effect fast-forward (host/ovr/pppstep.c, config pppffwd= / pppffwdchk=, docs/ppp-heap.md "Skip runs
# filled the heap"; 0.0.68's crash in Disney Castle's hangar): with pppffwdchk=1 a fast-forwarded effect's checks run
# in full, so its instances age and end as with pppffwd=0, while its later steps are still left out; with the
# time-only checks they pile up.  pppstep.c alone with stand-ins for the stepper and one effect; then against a copy
# whose checks ignore pppffwdchk, which must fail it.  ppp.c must keep pppffwdchk=1 the default.
grep -q '^int kh1_ppp_ffwd_chk=1;' "$ROOT/host/port/ppp.c" ||
  { echo "pppffwd_test: FAIL pppffwdchk=1 is not ppp.c's default" >&2; exit 1; }
PPPFFWDCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include"
  -I"$ROOT/host/ovr")
gcc "${PPPFFWDCC[@]}" -o "$W/pppffwd_test" "$ROOT/tests/host/pppffwd_test.c" "$ROOT/host/ovr/pppstep.c"
"$W/pppffwd_test" > "$W/pppffwd.log" || { cat "$W/pppffwd.log"; exit 1; }
tail -n 2 "$W/pppffwd.log"
sed 's/!kh1_ppp_ffwd_chk && //' "$ROOT/host/ovr/pppstep.c" > "$W/pppstep_mut.c"
[ "$(diff "$ROOT/host/ovr/pppstep.c" "$W/pppstep_mut.c" | grep -c '^>')" = 1 ] ||
  { echo "selftest: pppffwd mutant no longer applies to host/ovr/pppstep.c" >&2; exit 1; }
gcc "${PPPFFWDCC[@]}" -o "$W/pppffwd_mut" "$ROOT/tests/host/pppffwd_test.c" "$W/pppstep_mut.c"
if "$W/pppffwd_mut" > "$W/pppffwd_mut.log" 2>&1; then echo "pppffwd_test: mutant time-only checks not caught" >&2; exit 1; fi
echo "pppffwd_test: the mutant caught (the checks cut to their time)"
# #538 (host/ovr/hudicons.c func_00239368): the HUD's palette sheet is two variables the linker parts; what goes up to
# 0x3FD8 is both, in order.  A copy without the second part (the munny and EXP numbers' rows) must fail.
HUDCLUTCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include")
gcc "${HUDCLUTCC[@]}" -o "$W/hudclut_test" "$ROOT/tests/host/hudclut_test.c" "$ROOT/host/ovr/hudicons.c"
"$W/hudclut_test"
sed '/^    memcpy(kh1_hud_clut_sheet + HUD_CLUT_A, D_006483B0, HUD_CLUT_B);$/d' "$ROOT/host/ovr/hudicons.c" > "$W/hudicons_mut.c"
[ "$(diff "$ROOT/host/ovr/hudicons.c" "$W/hudicons_mut.c" | grep -c '^<')" = 1 ] ||
  { echo "selftest: hudclut mutant no longer applies to host/ovr/hudicons.c" >&2; exit 1; }
gcc "${HUDCLUTCC[@]}" -o "$W/hudclut_mut" "$ROOT/tests/host/hudclut_test.c" "$W/hudicons_mut.c"
if "$W/hudclut_mut" > "$W/hudclut_mut.log" 2>&1; then echo "hudclut_test: mutant without CSA 6 and 7 not caught" >&2; exit 1; fi
echo "hudclut_test: the mutant caught (the sheet without its second part)"
# #537 (host/vita/pad.c, config rcam= / rcaminv= / rcaminvx=): which way the right stick turns the camera, in the free
# mode and as L2 / R2, with each inversion.  pad.c itself, its two psp2 headers empty here; two copies that ignore
# rcaminvx= in one of the modes must fail.
mkdir -p "$W/rcam/psp2" "$W/rcam/host/vita" "$W/rcam/tests/host" "$W/rcam/third_party"
: > "$W/rcam/psp2/ctrl.h"; : > "$W/rcam/psp2/touch.h"
[ -e "$W/rcam/third_party/vita-port-kit" ] || ln -s "$ROOT/third_party/vita-port-kit" "$W/rcam/third_party/vita-port-kit"
cp "$ROOT/tests/host/rcam_test.c" "$W/rcam/tests/host/rcam_test.c"
RCAMCC=(${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu99 -O1 -Wall -Wextra -Wno-unused-parameter -Werror -DKH1_HOST -I"$W/rcam"
  -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/vita")
cp "$ROOT/host/vita/pad.c" "$W/rcam/host/vita/pad.c"
gcc "${RCAMCC[@]}" -o "$W/rcam_test" "$W/rcam/tests/host/rcam_test.c"
"$W/rcam_test"
for m in '/int dx = /s/kh1_vita_rcam_invx/0/' '/free_x = dead/s/kh1_vita_rcam_invx/0/'; do
  sed "$m" "$ROOT/host/vita/pad.c" > "$W/rcam/host/vita/pad.c"
  [ "$(diff "$ROOT/host/vita/pad.c" "$W/rcam/host/vita/pad.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: rcam mutant no longer applies to host/vita/pad.c: $m" >&2; exit 1; }
  gcc "${RCAMCC[@]}" -o "$W/rcam_mut" "$W/rcam/tests/host/rcam_test.c"
  if "$W/rcam_mut" > "$W/rcam_mut.log" 2>&1; then echo "rcam_test: mutant not caught: $m" >&2; exit 1; fi
done
echo "rcam_test: 2 of 2 mutants caught"
# #188 (#179, host/null/texrefuse.h, config texrefuse=): tex_lookup's memo of the texture cache's refusals against
# host/port/texcache.c at its budget (refused textures read 400 times with texrefuse=0, 4 with texrefuse=1; the same
# answers either way, a new stamp, an eviction and the period asked again).  Built as snapchunk_test is: the
# batch_test / cmdbuf_test section below needs gcc -m32, this one runs on macOS too.
gcc ${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
    -I"$ROOT/host/null" -o "$W/texrefuse_test" "$ROOT/tests/host/texrefuse_test.c" "$ROOT/host/port/texcache.c"
"$W/texrefuse_test" > "$W/texrefuse.log" || { cat "$W/texrefuse.log"; exit 1; }
tail -n 1 "$W/texrefuse.log"
# #499 (host/port/texcache.c heap_trim, config heapres=): the reserve the cache leaves in the heap, from old entries only
gcc ${SNAPCC[@]+"${SNAPCC[@]}"} -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
    -I"$ROOT/host/null" -o "$W/heapres_test" "$ROOT/tests/host/heapres_test.c" "$ROOT/host/port/texcache.c"
"$W/heapres_test" > "$W/heapres.log" || { cat "$W/heapres.log"; exit 1; }
tail -n 1 "$W/heapres.log"
if gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/dmawalk_test" \
     "$ROOT/tests/host/dmawalk_test.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" 2> "$W/dmawalk_cc.log"; then
  "$W/dmawalk_test" > "$W/dmawalk.log" || { grep -v '^kh1-host:   ' "$W/dmawalk.log"; exit 1; }
  tail -n 1 "$W/dmawalk.log"
  # 0.0.76: indexed layouts must match circular lookup and retain >128 live layouts safely.
  gcc -m32 -malign-double -std=gnu89 -O2 -Wall -Wextra -Werror -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      "$ROOT/tests/host/texcache_index_test.c" "$ROOT/host/port/texcache.c" -o "$W/texcache_index_test"
  "$W/texcache_index_test"
  python3 "$ROOT/tests/host/vu0r_mat_translate_test.py"
  gcc -m32 -msse2 -mfpmath=sse -std=gnu89 -O2 -fno-tree-vectorize -ffp-contract=off -Wall -Wextra -Werror \
      -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" "$ROOT/tests/host/vu0r_mat_test.c" -o "$W/vu0r_mat_test"
  "$W/vu0r_mat_test"
  gcc -m32 -malign-double -msse2 -mfpmath=sse -std=gnu89 -O2 -ffp-contract=off -fno-strict-aliasing \
      -ffunction-sections -fdata-sections -Wl,--gc-sections -DKH1_HOST -Wall -Wextra -Werror \
      -I"$ROOT/include" -I"$ROOT/host/include" "$ROOT/tests/host/primprep_test.c" \
      "$ROOT/host/port/primasm.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/depth.c" \
      "$ROOT/host/port/batch.c" "$ROOT/host/port/target.c" -o "$W/primprep_test"
  "$W/primprep_test"
  # PPP snapshots must own reused buffers and preserve the old decoder's vertices/state.
  gcc -m32 -malign-double -std=gnu89 -O1 -Wall -Wextra -Werror -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      "$ROOT/tests/host/ppp_batch_test.c" "$ROOT/host/port/ppp_batch.c" -o "$W/ppp_batch_test"
  "$W/ppp_batch_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -Wall -Wextra -Werror -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      "$ROOT/tests/host/ppp_scope_test.c" "$ROOT/host/port/ppp.c" "$ROOT/host/port/ppp_batch.c" -pthread -o "$W/ppp_scope_test"
  "$W/ppp_scope_test"
  # 2026-11-14 (pppref): the batches by reference, read late by a model of the GS queue
  gcc -m32 -malign-double -std=gnu89 -O1 -Wall -Wextra -Werror -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      "$ROOT/tests/host/ppp_ref_test.c" "$ROOT/host/port/ppp.c" "$ROOT/host/port/ppp_batch.c" -pthread -o "$W/ppp_ref_test"
  "$W/ppp_ref_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      "$ROOT/tests/host/ppp_render_test.c" "$ROOT/host/port/ppp_batch.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" \
      "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" "$ROOT/host/null/gsregs.c" \
      "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" -pthread -o "$W/ppp_render_test"
  "$W/ppp_render_test"
  # stage 9: the port override table's forms (host/ovr/forms.h) against the matching C; the x86 host runs their
  # scalar code, and each deliberately broken form (KH1_OVR_BREAK=1..8) must fail
  gcc -m32 -malign-double -msse2 -mfpmath=sse -std=gnu89 -O1 -w -ffp-contract=off -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ovr_test" "$ROOT/tests/host/ovr_test.c" -lm
  "$W/ovr_test" "$(quick_n 200000 50000)" > "$W/ovr.log" || { cat "$W/ovr.log"; exit 1; }
  tail -n 1 "$W/ovr.log"
  for k in $(breaks 8); do
    gcc -m32 -malign-double -msse2 -mfpmath=sse -std=gnu89 -O1 -w -ffp-contract=off -DKH1_HOST -DKH1_OVR_BREAK=$k -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ovr_break" "$ROOT/tests/host/ovr_test.c" -lm
    if "$W/ovr_break" 50000 > "$W/ovr_break.log"; then echo "ovr_test: KH1_OVR_BREAK=$k not caught"; exit 1; fi
  done
  echo "ovr_test: the deliberate breaks caught ($(breaks 8 | tr '\n' ' ')of 8)"
  # stage 9 round 2: an override that is a copy of the game's C (host/ovr/mdl.c) still has the source's text
  python3 -I "$ROOT/tools/host/ovrcopy.py" "$ROOT/host/ovr/mdl.c" "$ROOT/host/ovr/coll.c" || exit 1
  # session 147: kh1_bytes_same (host/null/bytesame.h) against memcmp, the host's form
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/bytesame_test" "$ROOT/tests/host/bytesame_test.c"
  "$W/bytesame_test" > "$W/bytesame.log" || { cat "$W/bytesame.log"; exit 1; }
  tail -n 1 "$W/bytesame.log"
  # 2026-11-09: sa_task contexts give their stacks back when their group is freed (host/port/tasks.c; the Gummi
  # flight's crash on the Vita)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/satask_test" "$ROOT/tests/host/satask_test.c"
  "$W/satask_test" > "$W/satask.log" || { cat "$W/satask.log"; exit 1; }
  tail -n 1 "$W/satask.log"
  # session 141: VIF1's data path in blocks (host/port/vu1.c) against the word-at-a-time reader it replaced
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/vu1feed_test" "$ROOT/tests/host/vu1feed_test.c" \
      "$ROOT/host/port/natdraw.c" "$ROOT/host/port/depth.c" -lm
  "$W/vu1feed_test" > "$W/vu1feed.log" || { cat "$W/vu1feed.log"; exit 1; }
  tail -n 1 "$W/vu1feed.log"
  # 2026-11-01: natchain's chain reader (host/port/vu1.c nc_*, vu1_draw.h) against VU memory, natchain 0-3
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DKH1_VU1_TR -I"$ROOT/tests/host/vu1chain" -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1chain_test" "$ROOT/tests/host/vu1chain_test.c" -lm
  later "$W/vu1chain.log" "$W/vu1chain_test"
  # 0.0.17: P13's parse on the GS worker (natp13w) against the game thread's (host/port/vu1_draw.h)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1p13w_test" "$ROOT/tests/host/vu1p13w_test.c" -lm
  "$W/vu1p13w_test" > "$W/vu1p13w.log" || { cat "$W/vu1p13w.log"; exit 1; }
  tail -n 1 "$W/vu1p13w.log"
  # 2026-11-09 (natp-rest): P5, P6, P7, P8, P16 handed over in P0's / P11's payloads (host/port/vu1_draw_rest.h)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1rest_test" "$ROOT/tests/host/vu1rest_test.c" -lm
  "$W/vu1rest_test" > "$W/vu1rest.log" || { cat "$W/vu1rest.log"; exit 1; }
  tail -n 1 "$W/vu1rest.log"
  # 2026-11-10: P14 (lit skinned) as P11's payload with each vertex's lit colour (host/port/vu1_draw.h nd_14)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1p14_test" "$ROOT/tests/host/vu1p14_test.c" -lm
  "$W/vu1p14_test" > "$W/vu1p14.log" || { cat "$W/vu1p14.log"; exit 1; }
  tail -n 1 "$W/vu1p14.log"
  # 2026-11-07: P13's GPU-skinned cache (natvb13=2 / 3, vu1_draw.h nd_13, natdraw.c) against the CPU's sums
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1p13vb_test" "$ROOT/tests/host/vu1p13vb_test.c" -lm
  "$W/vu1p13vb_test" > "$W/vu1p13vb.log" || { cat "$W/vu1p13vb.log"; exit 1; }
  tail -n 2 "$W/vu1p13vb.log"
  # 0.0.44: the opaque map cells' replay grouped by texture state (natgridsort, host/port/natgrid.c) against the game's order
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/natgrid_test" "$ROOT/tests/host/natgrid_test.c"
  "$W/natgrid_test" > "$W/natgrid.log" || { cat "$W/natgrid.log"; exit 1; }
  tail -n 2 "$W/natgrid.log" | head -n 1
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/natgridplan_test" "$ROOT/tests/host/natgridplan_test.c"
  "$W/natgridplan_test" > "$W/natgridplan.log" || { cat "$W/natgridplan.log"; exit 1; }
  tail -n 1 "$W/natgridplan.log"
  # 2026-11-15: P0's chain handed on from the list kept for the same cells (natgridmemo, host/port/natgrid.c)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/natgridmemo_test" "$ROOT/tests/host/natgridmemo_test.c"
  "$W/natgridmemo_test" > "$W/natgridmemo.log" || { cat "$W/natgridmemo.log"; exit 1; }
  tail -n 1 "$W/natgridmemo.log"
  # 0.0.45: P2 / P3's map-form cache (natvb3, vu1_draw.h nd_23, natdraw.c) against the CPU's fog and scroll
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1p23vb_test" "$ROOT/tests/host/vu1p23vb_test.c" -lm
  "$W/vu1p23vb_test" > "$W/vu1p23vb.log" || { cat "$W/vu1p23vb.log"; exit 1; }
  tail -n 2 "$W/vu1p23vb.log"
  # 0.0.42: P12's lit cache (natvb12, vu1_draw.h nd_12, natdraw.c) against the CPU's lighting
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1p12vb_test" "$ROOT/tests/host/vu1p12vb_test.c" -lm
  "$W/vu1p12vb_test" > "$W/vu1p12vb.log" || { cat "$W/vu1p12vb.log"; exit 1; }
  tail -n 1 "$W/vu1p12vb.log"
  # (natmats=32 too: the too-big path, which the default 64 never reaches)
  "$W/vu1p12vb_test" 32 > "$W/vu1p12vb32.log" || { cat "$W/vu1p12vb32.log"; exit 1; }
  tail -n 1 "$W/vu1p12vb32.log"
  # 2026-11-07: natcall's owed unpacks (vu1.c nc_owe / nc_flush) against writing every unpack at once
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/vu1owe_test" "$ROOT/tests/host/vu1owe_test.c" -lm
  "$W/vu1owe_test" > "$W/vu1owe.log" || { cat "$W/vu1owe.log"; exit 1; }
  tail -n 1 "$W/vu1owe.log"
  # 2026-11-08: natone's chains handed over as one (vu1.c kh1_vu1_bdraw) against the same chains packet by packet
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DKH1_VU1_TR -I"$ROOT/tests/host/vu1chain" -I"$ROOT/include" \
      -I"$ROOT/host/include" -o "$W/vu1one_test" "$ROOT/tests/host/vu1one_test.c" -lm
  later "$W/vu1one.log" "$W/vu1one_test"
  # session 141: the VU1 programs' four-lane FMACs with the MAC flag / OPMSUB against their scalar form, on
  # ARM with NEON under qemu-arm when the cross gcc and qemu are there (elsewhere the scalar form runs)
  if arm_ok "the VU1 NEON tests (vu0r_mat .. vu1p13vb)"; then
    # rap3fast: the P3 integer look-back against the float sorter on ARM's VFP
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/natmap_room_arm" \
        "$ROOT/tests/host/natmap_room_test.c" -lm
    qemu-arm "$W/natmap_room_arm" | tail -n 1
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -fno-tree-vectorize -ffp-contract=off -Wall -Wextra -Werror \
        -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
        "$ROOT/tests/host/vu0r_mat_test.c" -o "$W/vu0r_mat_arm"
    qemu-arm "$W/vu0r_mat_arm"
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -ffp-contract=off -fno-strict-aliasing \
        -ffunction-sections -fdata-sections -Wl,--gc-sections -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -Wall -Wextra -Werror -I"$ROOT/include" -I"$ROOT/host/include" \
        "$ROOT/tests/host/primprep_test.c" "$ROOT/host/port/primasm.c" "$ROOT/host/port/vertex.c" \
        "$ROOT/host/port/depth.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/target.c" -o "$W/primprep_arm"
    qemu-arm "$W/primprep_arm"
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off \
        -ffunction-sections -fdata-sections -Wl,--gc-sections -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/vu1neon_test" "$ROOT/tests/host/vu1neon_test.c" -lm
    qemu-arm "$W/vu1neon_test" 300000 > "$W/vu1neon.log" || { cat "$W/vu1neon.log"; exit 1; }
    tail -n 1 "$W/vu1neon.log"
    # 2026-11-14 (natdraw.c natfold): the native draws' NEON fold against the scalar one (natdraw_test's foldfast)
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/natdraw_arm" \
        "$ROOT/tests/host/natdraw_test.c" "$ROOT/host/port/natdraw.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/depth.c" -lm
    qemu-arm "$W/natdraw_arm" > "$W/natdraw_arm.log" || { cat "$W/natdraw_arm.log"; exit 1; }
    tail -n 1 "$W/natdraw_arm.log"
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ovr_arm" "$ROOT/tests/host/ovr_test.c" -lm
    qemu-arm "$W/ovr_arm" 300000 > "$W/ovr_arm.log" || { cat "$W/ovr_arm.log"; exit 1; }
    tail -n 1 "$W/ovr_arm.log"
    for k in 1 2 3 4 5 6 7 8; do
      arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
          -mfloat-abi=hard -static -DKH1_HOST -DKH1_OVR_BREAK=$k -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ovr_arm_break" "$ROOT/tests/host/ovr_test.c" -lm
      if qemu-arm "$W/ovr_arm_break" 50000 > "$W/ovr_arm_break.log"; then echo "ovr_test (ARM): KH1_OVR_BREAK=$k not caught"; exit 1; fi
    done
    # 2026-11-01: the VIF1 data path's NEON unpacks (from the walk's own words, renderer B's and A's formats) too
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/vu1feed_arm" "$ROOT/tests/host/vu1feed_test.c" \
        "$ROOT/host/port/natdraw.c" "$ROOT/host/port/depth.c" -lm
    qemu-arm "$W/vu1feed_arm" > "$W/vu1feed_arm.log" || { cat "$W/vu1feed_arm.log"; exit 1; }
    tail -n 1 "$W/vu1feed_arm.log"
    # 2026-11-01: and natchain's reader with P0's NEON colours
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -DKH1_VU1_TR -I"$ROOT/tests/host/vu1chain" -I"$ROOT/include" -I"$ROOT/host/include" \
        -o "$W/vu1chain_arm" "$ROOT/tests/host/vu1chain_test.c" -lm
    qemu-arm "$W/vu1chain_arm" > "$W/vu1chain_arm.log" || { cat "$W/vu1chain_arm.log"; exit 1; }
    tail -n 1 "$W/vu1chain_arm.log"
    # 2026-11-10 (ppp-native): the VU0 builders' ops in NEON (host/port/vu0r_ops.h, vu0r_fast.c) against their plain
    # form, bit for bit with the Vita's flush-to-zero; without it they must differ
    for nofz in "" -DKH1_VU0R_OPS_NOFZ; do
      arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
          -mfloat-abi=hard -static -DKH1_HOST $nofz -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/port" \
          -o "$W/vu0r_ops_arm" "$ROOT/tests/host/vu0r_ops_test.c" "$ROOT/tests/host/vu0r_ops_fast.c" "$ROOT/host/port/vu0.c" -lm
      if [ -z "$nofz" ]; then
        qemu-arm "$W/vu0r_ops_arm" > "$W/vu0r_ops_arm.log" || { cat "$W/vu0r_ops_arm.log"; exit 1; }
        tail -n 1 "$W/vu0r_ops_arm.log"
      elif qemu-arm "$W/vu0r_ops_arm" > /dev/null; then echo "vu0r_ops_test (ARM): no flush-to-zero not caught"; exit 1; fi
    done
    # 2026-11-16: the GS store's fast form (host/vita/gsstore.h, config gsstore=1) with NEON against the old loop
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
        -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsstore_arm" \
        "$ROOT/tests/host/gsstore_test.c"
    qemu-arm "$W/gsstore_arm" > "$W/gsstore_arm.log" || { cat "$W/gsstore_arm.log"; exit 1; }
    tail -n 1 "$W/gsstore_arm.log"
    # session 147: the large uploads' NEON compare (host/null/bytesame.h) against memcmp
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static -DKH1_HOST \
        -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/bytesame_arm" "$ROOT/tests/host/bytesame_test.c"
    qemu-arm "$W/bytesame_arm" > "$W/bytesame_arm.log" || { cat "$W/bytesame_arm.log"; exit 1; }
    tail -n 1 "$W/bytesame_arm.log"
    # session 148: the T8 / CT32 block uploads' NEON forms (host/null/gsmem.c band_*) against the model's slow path
    arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static -DKH1_HOST \
        -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsfast_arm" "$ROOT/tests/host/gsfast_test.c" "$ROOT/host/null/gsmem.c"
    qemu-arm "$W/gsfast_arm" up > "$W/gsfast_arm.log" || { cat "$W/gsfast_arm.log"; exit 1; }
    tail -n 1 "$W/gsfast_arm.log"
    # 2026-11-12 (stage 6): P2 / P3 past the far plane (natp23far) and P13's five-bone form (natvb13b5) with NEON
    for t in vu1p23vb vu1p13vb; do
      arm-linux-gnueabihf-gcc -std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon \
          -mfloat-abi=hard -static -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/${t}_arm" "$ROOT/tests/host/${t}_test.c" -lm
      qemu-arm "$W/${t}_arm" > "$W/${t}_arm.log" || { cat "$W/${t}_arm.log"; exit 1; }
      tail -n 2 "$W/${t}_arm.log"
    done
  fi
  # 2026-11-09: the VU0 packet builders' translator (tools/host/vu0r_translate.py) on its hand-written fixture
  python3 -I "$ROOT/tools/host/vu0r_translate.py" "$W/fixture_tr.c" --func func_00100000 \
      "$ROOT/tests/host/vu0r/fixture.s" 2 "$ROOT/tests/host/vu0r/data.s" > /dev/null
  gcc -m32 -malign-double -std=gnu89 -O1 -w -fno-strict-aliasing -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -I"$ROOT/host/port" -I"$W" -o "$W/vu0r_test" "$ROOT/tests/host/vu0r_test.c" "$ROOT/host/port/vu0.c" -lm
  "$W/vu0r_test" > "$W/vu0r.log" || { cat "$W/vu0r.log"; exit 1; }
  tail -n 1 "$W/vu0r.log"
  # 2026-11-11 (vu0-native): the hand-written func_001b8198 / func_001b3870 (host/port/vu0r_native.c) against both
  # forms of their translation on random calls, bit for bit (memory, PlatVu0, channel-2 writes); the translation of
  # the seven builders is made here (never committed)
  python3 -I "$ROOT/tools/host/vu0r_translate.py" "$W/vu0r_tr.c" --root "$ROOT/decomp" > /dev/null
  VU0RN="-std=gnu89 -w -fno-strict-aliasing -ffp-contract=off -DKH1_HOST -DKH1_VU0R_TR -I$ROOT/include -I$ROOT/host/include -I$ROOT/host/port -I$W"
  VU0RN_SRC="$ROOT/tests/host/vu0r_native_test.c $ROOT/tests/host/vu0r_native_tr.c $ROOT/host/port/vu0r_fast.c $ROOT/host/port/vu0r_native.c $ROOT/host/port/vu0.c $ROOT/host/port/b3870mesh.c $ROOT/host/port/pppnat.c $ROOT/host/port/view.c"
  gcc -m32 -malign-double -msse2 -mfpmath=sse -O1 $VU0RN -o "$W/vu0r_native_test" $VU0RN_SRC -lm
  later "$W/vu0r_native.log" "$W/vu0r_native_test" "$(quick_n 4000 1000)"
  if arm_ok "vu0r_native_test (ARM)"; then
    arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static $VU0RN -o "$W/vu0r_native_arm" $VU0RN_SRC -lm
    qemu-arm "$W/vu0r_native_arm" 4000 > "$W/vu0r_native_arm.log" || { cat "$W/vu0r_native_arm.log"; exit 1; }
    tail -n 1 "$W/vu0r_native_arm.log"
    for k in $(breaks 10); do
      arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static $VU0RN -DKH1_VU0RN_BREAK=$k \
          -o "$W/vu0r_native_arm_b" $VU0RN_SRC -lm
      if qemu-arm "$W/vu0r_native_arm_b" 2000 > /dev/null; then echo "vu0r_native_test (ARM): break $k not caught"; exit 1; fi
    done
  fi
  # 2026-11-10 (ppp-native): its ops forced inline (host/port/vu0r_fast.c) against the plain ones
  gcc -m32 -malign-double -msse2 -mfpmath=sse -std=gnu89 -O1 -w -fno-strict-aliasing -ffp-contract=off -DKH1_HOST \
      -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/port" -o "$W/vu0r_ops_test" "$ROOT/tests/host/vu0r_ops_test.c" \
      "$ROOT/tests/host/vu0r_ops_fast.c" "$ROOT/host/port/vu0.c" -lm
  "$W/vu0r_ops_test" > "$W/vu0r_ops.log" || { cat "$W/vu0r_ops.log"; exit 1; }
  tail -n 1 "$W/vu0r_ops.log"
  # 2026-11-13 (busy-profile): the translated builders' flagged FMACs' flags from the NEON result (vu0r_ops.h
  # vn_flags, config vu0rflags=) against the stored-and-compared form, and their runs of vclipw judged at once
  # (vu_clipw2-4, config vu0rclip=) against one after another, on ARM with the Vita's flush-to-zero; five
  # deliberate faults caught.  (vu0r_native_test's ARM run above compares the whole translations with it on.)
  if arm_ok "vu0r_flags_test (ARM)"; then
    FLAGSCC="-std=gnu89 -O2 -w -fno-strict-aliasing -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static -DKH1_HOST -I$ROOT/include -I$ROOT/host/include -I$ROOT/host/port"
    arm-linux-gnueabihf-gcc $FLAGSCC -o "$W/vu0r_flags_arm" "$ROOT/tests/host/vu0r_flags_test.c" -lm
    qemu-arm "$W/vu0r_flags_arm" 400000 > "$W/vu0r_flags.log" || { cat "$W/vu0r_flags.log"; exit 1; }
    tail -n 1 "$W/vu0r_flags.log"
    for k in 1 2 3; do
      arm-linux-gnueabihf-gcc $FLAGSCC -DKH1_VU0R_FLAGS_BREAK=$k -o "$W/vu0r_flags_b" "$ROOT/tests/host/vu0r_flags_test.c" -lm
      if qemu-arm "$W/vu0r_flags_b" 100000 > /dev/null; then echo "vu0r_flags_test (ARM): break $k not caught"; exit 1; fi
    done
    for k in 1 2; do
      arm-linux-gnueabihf-gcc $FLAGSCC -DKH1_VU0R_CLIP_BREAK=$k -o "$W/vu0r_flags_b" "$ROOT/tests/host/vu0r_flags_test.c" -lm
      if qemu-arm "$W/vu0r_flags_b" 100000 > /dev/null; then echo "vu0r_flags_test (ARM): clip break $k not caught"; exit 1; fi
    done
  fi
  # 2026-11-13 (busy-profile): the VU0 macro ops inlined into the ppp files (host/include/platform/vu0inl.h, config
  # vu0inl=) against vu0.c's functions, bit for bit: random ops, and the 205 calls of kemdl / keshpdtt with their
  # constant arguments (taken from the sources here); four deliberate faults caught; on ARM under qemu-arm too
  grep -ohE 'PlatVu0(Fmac|Move|Ftoi|Itof|Div)\([A-Z0-9_, -]+\);' "$ROOT/src/ppp/kemdl.nostrict.c" \
      "$ROOT/src/ppp/keshpdtt.nostrict.c" | sed -E 's/^(.*);$/BOTH(\1);/' > "$W/vu0inl_calls.inc"
  [ "$(wc -l < "$W/vu0inl_calls.inc")" -ge 200 ] || { echo "vu0inl_test: the ppp files' calls not found"; exit 1; }
  VU0INL="-std=gnu89 -w -fno-strict-aliasing -ffp-contract=off -DKH1_HOST -I$ROOT/include -I$ROOT/host/include -I$W"
  gcc -m32 -malign-double -msse2 -mfpmath=sse -O2 $VU0INL -o "$W/vu0inl_test" "$ROOT/tests/host/vu0inl_test.c" "$ROOT/host/port/vu0.c" -lm
  "$W/vu0inl_test" "$(quick_n 20000 5000)" > "$W/vu0inl.log" || { cat "$W/vu0inl.log"; exit 1; }
  tail -n 1 "$W/vu0inl.log"
  for k in $(breaks 4); do
    gcc -m32 -malign-double -msse2 -mfpmath=sse -O2 $VU0INL -DKH1_VU0INL_BREAK=$k -o "$W/vu0inl_b" "$ROOT/tests/host/vu0inl_test.c" "$ROOT/host/port/vu0.c" -lm
    if "$W/vu0inl_b" 5000 > /dev/null; then echo "vu0inl_test: break $k not caught"; exit 1; fi
  done
  if arm_ok "vu0inl_test (ARM)"; then
    arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static $VU0INL -o "$W/vu0inl_arm" \
        "$ROOT/tests/host/vu0inl_test.c" "$ROOT/host/port/vu0.c" -lm
    qemu-arm "$W/vu0inl_arm" 20000 > "$W/vu0inl_arm.log" || { cat "$W/vu0inl_arm.log"; exit 1; }
    tail -n 1 "$W/vu0inl_arm.log"
    for k in 1 2 3 4; do
      arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static $VU0INL -DKH1_VU0INL_BREAK=$k \
          -o "$W/vu0inl_arm_b" "$ROOT/tests/host/vu0inl_test.c" "$ROOT/host/port/vu0.c" -lm
      if qemu-arm "$W/vu0inl_arm_b" 5000 > /dev/null; then echo "vu0inl_test (ARM): break $k not caught"; exit 1; fi
    done
  fi
  # the GS register file it feeds (host/null/gsregs.c, session 79)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsregs_test" \
      "$ROOT/tests/host/gsregs_test.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c"
  "$W/gsregs_test" > "$W/gsregs.log" || { grep -v '^kh1-host:' "$W/gsregs.log"; exit 1; }
  tail -n 1 "$W/gsregs.log"
  # the GS worker's queue and the recording queue on the GPU frame's thread (host/null/gsqueue.c, session 146)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsqueue_test" \
      "$ROOT/tests/host/gsqueue_test.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c"
  "$W/gsqueue_test" > "$W/gsqueue.log" || { cat "$W/gsqueue.log"; exit 1; }
  tail -n 1 "$W/gsqueue.log"
  # 2026-11-09 (item B): the recording queue on a thread of its own, posting the GPU thread's jobs (recthread=1)
  "$W/gsqueue_test" thread > "$W/gsqueue_thread.log" || { cat "$W/gsqueue_thread.log"; exit 1; }
  tail -n 1 "$W/gsqueue_thread.log"
  # 2026-11-14 (qwake=): and with a wake after every op, the code before
  "$W/gsqueue_test" plain w > "$W/gsqueue_w.log" || { cat "$W/gsqueue_w.log"; exit 1; }
  "$W/gsqueue_test" thread w > "$W/gsqueue_tw.log" || { cat "$W/gsqueue_tw.log"; exit 1; }
  tail -n 2 "$W/gsqueue_w.log" | head -n 1
  # #430 (host/null/pipes.c frame_op): the frame op by each of its routes (recq=, recframe=, recthread=) hands the hook the
  # same frames and natvb numbers, none published before the hook has read its frame.  Linked with
  # pipes.c and the recorder.
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DKH1_GSQ_FRAMES -I"$ROOT/include" -I"$ROOT/host/include" \
      -I"$ROOT/host/null" -o "$W/gsqueue_frames" \
      "$ROOT/tests/host/gsqueue_test.c" "$ROOT/host/null/pipes.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
      "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
      "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
      "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
      "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" \
      "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
      "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
  "$W/gsqueue_frames" frames > "$W/gsqueue_frames.log" || { cat "$W/gsqueue_frames.log"; exit 1; }
  tail -n 1 "$W/gsqueue_frames.log"
  # the GS memory it feeds (host/null/gsmem.c, session 80)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsmem_test" \
      "$ROOT/tests/host/gsmem_test.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c"
  "$W/gsmem_test" > "$W/gsmem.log" || { grep -v '^kh1-host:' "$W/gsmem.log"; exit 1; }
  tail -n 1 "$W/gsmem.log"
  # its fast paths against the model with them off (host/null/gsmem.c, session 135)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsfast_test" \
      "$ROOT/tests/host/gsfast_test.c" "$ROOT/host/null/gsmem.c"
  later "$W/gsfast.log" "$W/gsfast_test"
  # 2026-11-07: kept blocks copied when read (gsmem.c lz_*) with a small kept pool, so it starts again often
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DKB_BLKS=1024 -DKB_ENTS=128 -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/gsfast_lz" "$ROOT/tests/host/gsfast_test.c" "$ROOT/host/null/gsmem.c"
  later "$W/gsfast_lz.log" "$W/gsfast_lz" lz
  # 2026-11-15: the frame copy's block ids (gsmem.c blk_id, docs/target-uploads.md "Stamps") against its bytes
  later "$W/gsfast_id.log" "$W/gsfast_test" id
  # 2026-11-16 (road step 11, gsmem.c srcsig): a memo-hashed signature's waiting blocks stored, not left as frame-copy notes
  later "$W/gsfast_sig.log" "$W/gsfast_test" sig
  # 2026-12-11 (gsmem.c sigct32): a copy of gsmem.c whose sig_flush stores the CT32 bindings' blocks too must fail it
  sed 's/if (kh1_gsmem_sigct32 \&\& psm == KH1_PSMCT32) {/if (kh1_gsmem_sigct32 \&\& psm == 99) {/' \
    "$ROOT/host/null/gsmem.c" > "$W/gsmem_sigmut.c"
  [ "$(diff "$ROOT/host/null/gsmem.c" "$W/gsmem_sigmut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: sigct32 mutant no longer applies to host/null/gsmem.c" >&2; exit 1; }
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/null" \
      -o "$W/gsfast_sigmut" "$ROOT/tests/host/gsfast_test.c" "$W/gsmem_sigmut.c"
  if "$W/gsfast_sigmut" sig > "$W/gsfast_sigmut.log"; then echo "gsfast_test: sigct32 mutant not caught" >&2; exit 1; fi
  echo "gsfast_test: the sigct32 mutant caught"
  # natrec-8 (gsmem.c sigany): a copy whose sig_flush stores the other PSMs' bindings' blocks too must fail it
  sed 's/} else if (kh1_gsmem_sigany \&\& psm != KH1_PSMCT32) {/} else if (kh1_gsmem_sigany \&\& psm == 99) {/' \
    "$ROOT/host/null/gsmem.c" > "$W/gsmem_sigamut.c"
  [ "$(diff "$ROOT/host/null/gsmem.c" "$W/gsmem_sigamut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: sigany mutant no longer applies to host/null/gsmem.c" >&2; exit 1; }
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/null" \
      -o "$W/gsfast_sigamut" "$ROOT/tests/host/gsfast_test.c" "$W/gsmem_sigamut.c"
  if "$W/gsfast_sigamut" sig > "$W/gsfast_sigamut.log"; then echo "gsfast_test: sigany mutant not caught" >&2; exit 1; fi
  echo "gsfast_test: the sigany mutant caught"
  # #547 (gsmem.c atrows): copies whose address tables, made in runs of a block, keep the first row's block starts, miss a
  # page or call no format's blocks whole must fail gsfast_test's atrows, and the check mode (atrows=2) must itself count
  # what each gets wrong (NAME|what it counts|sed expression, each on exactly one line)
  ATROWS_MUT=(
    'starts-not-renewed|addresses|s/if (y == y0 || !(y \& (bhgt - 1)))/if (y == y0)/'
    'highest-page|pages|s/^                if (p > pg->hi) pg->hi = p;$/                ;/'
    'never-whole|answers|s/return at_made\[psm\] == 3;/return at_made[psm] == 1;/'
  )
  for m in "${ATROWS_MUT[@]}"; do
    what=${m#*|} what=${what%%|*}
    sed "${m#*|*|}" "$ROOT/host/null/gsmem.c" > "$W/gsmem_rowmut.c"
    [ "$(diff "$ROOT/host/null/gsmem.c" "$W/gsmem_rowmut.c" | grep -c '^>')" = 1 ] ||
      { echo "selftest: atrows mutant ${m%%|*} no longer applies to host/null/gsmem.c" >&2; exit 1; }
    gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/null" \
        -o "$W/gsfast_rowmut" "$ROOT/tests/host/gsfast_test.c" "$W/gsmem_rowmut.c"
    if "$W/gsfast_rowmut" atrows > "$W/gsfast_rowmut.log"; then echo "gsfast_test: atrows mutant ${m%%|*} not caught" >&2; exit 1; fi
    grep -q "atrows=2 counts as wrong:.* $what [1-9]" "$W/gsfast_rowmut.log" ||
      { echo "gsfast_test: atrows mutant ${m%%|*}: the check mode counts no wrong $what" >&2; exit 1; }
  done
  echo "gsfast_test: the atrows mutants caught, by the check mode too (${#ATROWS_MUT[@]} of ${#ATROWS_MUT[@]})"
  # #516 (gsmem.c ldunder): an unchanged upload over blocks that only wait in another source, ldunder 0, 1 and 2 alike
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DSEEDS=20 -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ldunder_test" \
      "$ROOT/tests/host/ldunder_test.c" "$ROOT/host/null/gsmem.c"
  later "$W/ldunder.log" "$W/ldunder_test"
  # a copy of gsmem.c that takes GS memory's bytes under a waiting block as held whatever was stored: its check mode counts it
  sed 's/(sb_of\[b\] ? und\[b\].ver : blk_ver\[b\]) > v/(sb_of[b] ? 0 : blk_ver[b]) > v/' \
    "$ROOT/host/null/gsmem.c" > "$W/gsmem_undmut.c"
  [ "$(diff "$ROOT/host/null/gsmem.c" "$W/gsmem_undmut.c" | grep -c '^>')" = 1 ] ||
    { echo "selftest: ldunder mutant no longer applies to host/null/gsmem.c" >&2; exit 1; }
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DSEEDS=5 -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/null" \
      -o "$W/ldunder_mut" "$ROOT/tests/host/ldunder_test.c" "$W/gsmem_undmut.c"
  "$W/ldunder_mut" mut > "$W/ldunder_mut.log" || { echo "ldunder_test: the ldunder mutant not caught" >&2; exit 1; }
  echo "ldunder_test: the ldunder mutant caught"
  # the 2D canvas map and the full-screen rules (host/port/canvas.c, session 93)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/canvas_test" \
      "$ROOT/tests/host/canvas_test.c" "$ROOT/host/port/canvas.c" "$ROOT/host/port/view.c"
  "$W/canvas_test" > "$W/canvas.log" || { cat "$W/canvas.log"; exit 1; }
  tail -n 1 "$W/canvas.log"
  # the port's palette cache keyed by the CLUT entries loaded (host/port/palcache.c, session 116)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/palcache_test" \
      "$ROOT/tests/host/palcache_test.c" "$ROOT/host/port/palcache.c" "$ROOT/host/null/gsmem.c"
  "$W/palcache_test" > "$W/palcache.log" || { cat "$W/palcache.log"; exit 1; }
  tail -n 1 "$W/palcache.log"
  # a decoded-texture cache's key: page stamps against the bytes (renderer-spec 4.13 "Session 117")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/texcache_test" \
      "$ROOT/tests/host/texcache_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/texcache.c"
  "$W/texcache_test" > "$W/texcache.log" || { cat "$W/texcache.log"; exit 1; }
  tail -n 1 "$W/texcache.log"
  # the texture formats a port uploads and TEXA in the shader (renderer-spec 4.13 "Session 119")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/texfmt_test" \
      "$ROOT/tests/host/texfmt_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/texcache.c" \
      "$ROOT/host/port/texfmt.c"
  "$W/texfmt_test" > "$W/texfmt.log" || { cat "$W/texfmt.log"; exit 1; }
  tail -n 1 "$W/texfmt.log"
  # 2026-11-13 (docs/native-map-renderer.md M1): the map cell reader on a made-up stream (the 180 map files'
  # totals: natmap_test with the user's extracted maps as arguments, never committed)
  gcc -m32 -malign-double -std=gnu89 -O2 -Wall -Wextra -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/natmap_test" \
      "$ROOT/tests/host/natmap_test.c" "$ROOT/host/port/natmap.c"
  "$W/natmap_test" > "$W/natmap.log" || { cat "$W/natmap.log"; exit 1; }
  tail -n 1 "$W/natmap.log"
  # M2: the room's geometry against nd_0 / nd_23 + put0 / put3 + kh1_nat_tris0 (with the user's maps as arguments; built
  # and run empty here)
  gcc -m32 -malign-double -msse2 -mfpmath=sse -ffp-contract=off -std=gnu89 -O2 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/natmap_room_test" \
      "$ROOT/tests/host/natmap_room_test.c" -lm
  "$W/natmap_room_test" > "$W/natmap_room.log" || { cat "$W/natmap_room.log"; exit 1; }
  tail -n 1 "$W/natmap_room.log"
  # #548 (natmap.c p3_layers, config rap3layer=): mutants of the order in layers, NAME|sed expression on natmap.c (each
  # must change exactly one line and fail the test of the layers alone)
  NATLAYER_MUT=('over another state in the same layer|s/^\( *\)m = l + 1; \/\* over another/\1m = l; \/* over another/'
                'a rectangle in its first tile only|s/x1 = p3_tile(b\[2\]), y0/x1 = x0, y0/'
                'no limit to the search|s/ || steps > P3_LSTEPS) break;/) break;/'
                'a batch with no bound no barrier|s/p3_inf\[i\] ? (k < 2 ? P3_KMIN : P3_KMAX) : p3_key/p3_key/')
  for i in $(breaks ${#NATLAYER_MUT[@]}); do
    m=${NATLAYER_MUT[$((i - 1))]}
    sed "${m#*|}" "$ROOT/host/port/natmap.c" > "$W/natlayer_natmap.c"
    [ "$(diff "$ROOT/host/port/natmap.c" "$W/natlayer_natmap.c" | grep -c '^>')" = 1 ] ||
      { echo "selftest: natlayer mutant ${m%%|*} no longer applies to host/port/natmap.c" >&2; exit 1; }
    gcc -m32 -malign-double -msse2 -mfpmath=sse -ffp-contract=off -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" \
        -I"$ROOT/host/include" -I"$ROOT/host/port" -DNATMAP_C="\"$W/natlayer_natmap.c\"" -o "$W/natlayer_mut" \
        "$ROOT/tests/host/natmap_room_test.c" -lm
    if "$W/natlayer_mut" layers > "$W/natlayer_mut.log"; then
      echo "natmap_room_test: mutant ${m%%|*} not caught" >&2; exit 1
    fi
  done
  echo "natmap_room_test: the layers' mutants caught ($(breaks ${#NATLAYER_MUT[@]} | wc -l | tr -d ' ') tried)"
  # 2026-11-13 (docs/native-objects-renderer.md O2): the model part reader, run empty here (the user's extracted
  # models: natobj_test build/natobj-models/*.mdls)
  gcc -m32 -malign-double -std=gnu89 -O2 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/natobj_test" \
      "$ROOT/tests/host/natobj_test.c" -lm
  "$W/natobj_test" > "$W/natobj.log" || { cat "$W/natobj.log"; exit 1; }
  tail -n 1 "$W/natobj.log"
  # #336: natobj13 (skinned parts, #311's merged slot) on Traverse Town's event models when the user has extracted
  # them (docs/native-objects-renderer.md "The event models in the selftest"; a folder under build/, ignored by git,
  # or KH1_NATOBJ_EV=DIR): every skinned part built (0 refused for any reason), the walk 0 differ, parts merged
  NOEV=${KH1_NATOBJ_EV:-$ROOT/build/natobj-models-ev}
  if compgen -G "$NOEV/*.mdls" > /dev/null; then
    "$W/natobj_test" "$NOEV"/*.mdls > "$W/natobj_ev.log" || { cat "$W/natobj_ev.log"; exit 1; }
    sk=$(grep '^natobj_test: natobj13 (' "$W/natobj_ev.log" || true)
    sw=$(grep '^natobj_test: natobj13 walk' "$W/natobj_ev.log" || true)
    ok=1 nsk=0
    if [[ $sk =~ :\ ([1-9][0-9]*)\ parts,\ ([0-9]+)\ equal ]]; then
      nsk=${BASH_REMATCH[1]}; [ "$nsk" = "${BASH_REMATCH[2]}" ] || ok=0
    else ok=0; fi
    [[ $sk == *"refused: bones 0, slot before the part 0, index stream 0, palette 0, weight 0, room 0, PRIM 0, record 0" ]] || ok=0
    [[ $sw =~ ,\ 0\ differ\;\ [1-9][0-9]*\ parts\ with ]] || ok=0
    [[ $sw =~ \;\ [1-9][0-9]*\ merged\ slots\ in\ payloads$ ]] || ok=0
    if [ "$ok" != 1 ]; then
      cat "$W/natobj_ev.log"
      echo "selftest: natobj_test on $NOEV: a skinned part refused or the merged-slot check failed" >&2; exit 1
    fi
    echo "natobj_test (event models, $(ls "$NOEV"/*.mdls | wc -l | tr -d ' ') files): natobj13 $nsk skinned parts, all equal, 0 refused"
    echo "natobj_test (event models): ${sw#*(#311): }"
  else
    echo "selftest: no $NOEV/*.mdls, natobj_test on the event models skipped" \
         "(docs/native-objects-renderer.md \"The event models in the selftest\")"
  fi
  # 2026-11-12 (vitagl.c texswz): the swizzled layout against vitaGL's own swizzle loop
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/texswz_test" \
      "$ROOT/tests/host/texswz_test.c" "$ROOT/host/port/texfmt.c"
  later "$W/texswz.log" "$W/texswz_test"
  # the texture function and the sampler state a port's shader runs (renderer-spec 4.13 "Session 120")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/texfunc_test" \
      "$ROOT/tests/host/texfunc_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/texfmt.c" \
      "$ROOT/host/port/texfunc.c"
  "$W/texfunc_test" > "$W/texfunc.log" || { cat "$W/texfunc.log"; exit 1; }
  tail -n 1 "$W/texfunc.log"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/sampler_test" \
      "$ROOT/tests/host/sampler_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/sampler.c" \
      "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texcache.c"
  later "$W/sampler.log" "$W/sampler_test"
  # the blend state, alpha test and destination alpha a port's GPU runs (renderer-spec 4.13 "Session 121")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/blend_test" \
      "$ROOT/tests/host/blend_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/blend.c"
  later "$W/blend.log" "$W/blend_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/atest_test" \
      "$ROOT/tests/host/atest_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c"
  later "$W/atest.log" "$W/atest_test"
  # natra-9: the alpha test that cannot fail (host/port/atfree.c); #471: with pipes.c and the recorder, its texture and
  # palette refilled by the GS worker before the draw is recorded
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/atfree_test" \
      "$ROOT/tests/host/atfree_test.c" "$ROOT/host/port/atfree.c" "$ROOT/host/null/pipes.c" "$ROOT/host/null/gsregs.c" \
      "$ROOT/host/null/gsmem.c" \
      "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
      "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
      "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
      "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" \
      "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
      "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
  later "$W/atfree.log" "$W/atfree_test"
  # the depth state, fog and primitive assembly a port's GPU runs (renderer-spec 4.13 "Session 122")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/depth_test" \
      "$ROOT/tests/host/depth_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/depth.c" "$ROOT/host/port/atest.c"
  later "$W/depth.log" "$W/depth_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/fog_test" \
      "$ROOT/tests/host/fog_test.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/fog.c" "$ROOT/host/port/blend.c" \
      "$ROOT/host/port/texfunc.c"
  later "$W/fog.log" "$W/fog_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/primasm_test" \
      "$ROOT/tests/host/primasm_test.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" \
      "$ROOT/host/port/primasm.c"
  "$W/primasm_test" > "$W/primasm.log" || { cat "$W/primasm.log"; exit 1; }
  tail -n 1 "$W/primasm.log"
  # the whole draw state as GPU pipelines, shaders and uniforms (renderer-spec 4.13 "Session 123")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/drawstate_test" \
      "$ROOT/tests/host/drawstate_test.c" "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" \
      "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" \
      "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c"
  "$W/drawstate_test" > "$W/drawstate.log" || { cat "$W/drawstate.log"; exit 1; }
  tail -n 1 "$W/drawstate.log"
  # render targets, the viewport and the scissor (renderer-spec 4.13 "Session 123")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/target_test" \
      "$ROOT/tests/host/target_test.c" "$ROOT/host/port/target.c" "$ROOT/host/port/canvas.c" \
      "$ROOT/host/null/gsmem.c"
  "$W/target_test" > "$W/target.log" || { cat "$W/target.log"; exit 1; }
  tail -n 1 "$W/target.log"
  # the GPU vertex and the batches (renderer-spec 4.13 "Session 124")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/vertex_test" \
      "$ROOT/tests/host/vertex_test.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/depth.c" \
      "$ROOT/host/port/primasm.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" \
      "$ROOT/host/port/atest.c" "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c"
  "$W/vertex_test" > "$W/vertex.log" || { cat "$W/vertex.log"; exit 1; }
  tail -n 1 "$W/vertex.log"
  # the native renderer's fold and triangle list against the GS path's vertex and P18's cull (docs/native-renderer.md)
  gcc -m32 -malign-double -msse2 -mfpmath=sse -ffp-contract=off -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/natdraw_test" \
      "$ROOT/tests/host/natdraw_test.c" "$ROOT/host/port/natdraw.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/depth.c"
  "$W/natdraw_test" > "$W/natdraw.log" || { cat "$W/natdraw.log"; exit 1; }
  tail -n 1 "$W/natdraw.log"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/batch_test" \
      "$ROOT/tests/host/batch_test.c" "$ROOT/host/null/pipes.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
      "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
      "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
      "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
      "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
      "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
  "$W/batch_test" > "$W/batch.log" || { cat "$W/batch.log"; exit 1; }
  tail -n 1 "$W/batch.log"
  # the per-frame vertex and uniform rings (renderer-spec 4.13 "Session 125")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ring_test" \
      "$ROOT/tests/host/ring_test.c" "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c"
  "$W/ring_test" > "$W/ring.log" || { cat "$W/ring.log"; exit 1; }
  tail -n 1 "$W/ring.log"
  # the draw list as GPU commands, the passes' load / store needs (renderer-spec 4.13 "Session 126")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/cmdbuf_test" \
      "$ROOT/tests/host/cmdbuf_test.c" "$ROOT/host/null/pipes.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
      "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
      "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
      "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
      "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
      "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
  "$W/cmdbuf_test" > "$W/cmdbuf.log" || { grep -v '^kh1-host:' "$W/cmdbuf.log"; exit 1; }
  tail -n 1 "$W/cmdbuf.log"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -ffunction-sections -fdata-sections \
      -I"$ROOT/include" -I"$ROOT/host/include" -Wl,--gc-sections "$ROOT/tests/host/jcdiag_test.c" -o "$W/jcdiag_test"
  "$W/jcdiag_test" 4096
  "$W/jcdiag_test" 8192
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -ffunction-sections -fdata-sections \
      -I"$ROOT/include" -I"$ROOT/host/include" -Wl,--gc-sections "$ROOT/tests/host/jcsplit_test.c" -o "$W/jcsplit_test"
  "$W/jcsplit_test" 4096
  "$W/jcsplit_test" 8192
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -ffunction-sections -fdata-sections \
      -I"$ROOT/include" -I"$ROOT/host/include" -Wl,--gc-sections "$ROOT/tests/host/jcworld_test.c" -o "$W/jcworld_test"
  "$W/jcworld_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -ffunction-sections -fdata-sections \
      -I"$ROOT/include" -I"$ROOT/host/include" -Wl,--gc-sections "$ROOT/tests/host/jcahead_test.c" -o "$W/jcahead_test"
  "$W/jcahead_test"
  # 2026-11-17 (#154, natdraw.c natvbahead): natvb's ring full of hot runs, new runs placed within a few frames
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -ffunction-sections -fdata-sections \
      -I"$ROOT/include" -I"$ROOT/host/include" -Wl,--gc-sections "$ROOT/tests/host/vbahead_test.c" \
      "$ROOT/host/port/vertex.c" "$ROOT/host/port/depth.c" -lm -o "$W/vbahead_test"
  "$W/vbahead_test"
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -ffunction-sections -fdata-sections \
      -I"$ROOT/include" -I"$ROOT/host/include" -Wl,--gc-sections "$ROOT/tests/host/jcplan_test.c" -o "$W/jcplan_test"
  "$W/jcplan_test"
  # 0.0.96 (cmdbuf.c primbulk): the GS path's ops of many primitives, recorded one at a time and in bulk: the same frames
  for b in 0 1; do
    gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -DKH1_PRIMBULK_DEFAULT=$b -I"$ROOT/include" -I"$ROOT/host/include" \
        -o "$W/primbulk_test_$b" "$ROOT/tests/host/primbulk_test.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
        "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
        "$ROOT/host/port/canvas.c" "$ROOT/host/port/batch.c" "$ROOT/host/port/vertex.c" "$ROOT/host/port/target.c" \
        "$ROOT/host/port/drawstate.c" "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/depth.c" \
        "$ROOT/host/port/sampler.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/primasm.c" \
        "$ROOT/host/port/ring.c" "$ROOT/third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c" "$ROOT/host/port/cmdbuf.c" "$ROOT/host/port/drawstat.c" "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c" \
        "$ROOT/host/port/shadergen.c" "$ROOT/host/port/gxmrec.c" "$ROOT/host/port/natdraw.c"
    "$W/primbulk_test_$b" > "$W/primbulk_$b.log" || { grep -v '^kh1-host:' "$W/primbulk_$b.log"; exit 1; }
  done
  cmp -s <(grep hash "$W/primbulk_0.log") <(grep hash "$W/primbulk_1.log") || { echo "primbulk_test: primbulk 0 and 1 record different frames"; diff "$W/primbulk_0.log" "$W/primbulk_1.log"; exit 1; }
  tail -n 1 "$W/primbulk_1.log"
  # 2026-11-14 (the recording's cuts: statememo, keymemo, primfirst, natrecskip): off, and in their check modes, the
  # same frames as the defaults
  for c in 0 2; do
    "$W/primbulk_test_1" $c > "$W/primbulk_c$c.log" || { grep -v '^kh1-host:' "$W/primbulk_c$c.log"; exit 1; }
    cmp -s <(grep hash "$W/primbulk_1.log") <(grep hash "$W/primbulk_c$c.log") || { echo "primbulk_test: the recording's cuts at $c record different frames"; diff "$W/primbulk_1.log" "$W/primbulk_c$c.log"; exit 1; }
  done
  grep statememo "$W/primbulk_1.log"
  # the shaders as Cg source, read back and run against the models (renderer-spec 4.13 "Session 127")
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/shadergen_test" \
      "$ROOT/tests/host/shadergen_test.c" "$ROOT/host/port/shadergen.c" "$ROOT/host/port/texfunc.c" "$ROOT/host/port/fog.c" \
      "$ROOT/host/port/blend.c" "$ROOT/host/port/atest.c" "$ROOT/host/port/texfmt.c" "$ROOT/host/port/sampler.c" \
      "$ROOT/host/port/vertex.c" "$ROOT/host/port/drawstate.c" "$ROOT/host/port/depth.c" "$ROOT/host/port/primasm.c" \
      "$ROOT/host/port/target.c" "$ROOT/host/port/canvas.c"
  later "$W/shadergen.log" "$W/shadergen_test"
  # the host "present" (host/null/present.c, KH1_HOST_SHOT, session 94)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/present_test" \
      "$ROOT/tests/host/present_test.c" "$ROOT/host/null/present.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" \
      "$ROOT/host/port/palcache.c" "$ROOT/host/port/texcache.c"
  "$W/present_test" "$W" > "$W/present.log" || { grep -v '^kh1-host:' "$W/present.log"; exit 1; }
  tail -n 1 "$W/present.log"
  # #414: the full-screen packets' own table (host/port/fullscreen.c) under the walk: the underwater sway's copy, queued
  # by reference in a chain of its own, is stretched and nothing round it; without its row the copy stays 4:3
  # #546: a copy one texel a pixel keeps the packet's own half texel; the frame copy's row without it (as before) fails
  sed '/D_002A5CE0, KH1_FS_X/d' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_noref.c"
  sed 's/"frame copy", 8 }/"frame copy" }/' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_half.c"
  for t in "$ROOT/host/port/fullscreen.c" "$W/fullscreen_noref.c" "$W/fullscreen_half.c"; do
    gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/fullscreen_test" \
        "$ROOT/tests/host/fullscreen_test.c" "$t" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
        "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c"
    if [ "$t" = "$W/fullscreen_noref.c" ]; then
      if "$W/fullscreen_test" > "$W/fullscreen_noref.log"; then echo "fullscreen_test: the sway's copy left 4:3 not caught"; exit 1; fi
    elif [ "$t" = "$W/fullscreen_half.c" ]; then
      if "$W/fullscreen_test" > "$W/fullscreen_half.log"; then echo "fullscreen_test: the frame copy's half texel stretched not caught"; exit 1; fi
    else
      "$W/fullscreen_test" > "$W/fullscreen.log" || { grep -v '^kh1-host:' "$W/fullscreen.log"; exit 1; }
      grep -v '^kh1-host:' "$W/fullscreen.log" | tail -n 1
    fi
  done
  # the image loads and stores (host/null/gsimage.c, session 101): 5.1an's shapes under a wide view
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/gsimage_test" \
      "$ROOT/tests/host/gsimage_test.c" "$ROOT/host/null/gsimage.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c"
  "$W/gsimage_test" > "$W/gsimage.log" || { cat "$W/gsimage.log"; exit 1; }
  tail -n 1 "$W/gsimage.log"
  # the lens flare's visibility count on that store (kelnscls.nostrict.c func_00192958, session 103)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -fno-strict-aliasing -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/src" \
      -o "$W/flare_test" "$ROOT/tests/host/flare_test.c" "$ROOT/src/ppp/kelnscls.nostrict.c" \
      "$ROOT/host/port/libvu0.c" "$ROOT/host/null/gsimage.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" -lm
  "$W/flare_test" > "$W/flare.log" || { cat "$W/flare.log"; exit 1; }
  tail -n 1 "$W/flare.log"
  # the depth stores answered without the sync (gsimage.c zstore_fast, config zstore=), the worker running
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/zstore_test" \
      "$ROOT/tests/host/zstore_test.c" "$ROOT/host/null/gsimage.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" -lpthread
  "$W/zstore_test" > "$W/zstore.log" || { cat "$W/zstore.log"; exit 1; }
  tail -n 1 "$W/zstore.log"
  # 2026-11-16: the GS store's fast form's scalar rows (host/vita/gsstore.h) against the old loop (SSE floats: no x87
  # excess precision, as the Vita's single-precision VFP)
  gcc -m32 -msse2 -mfpmath=sse -std=gnu89 -O1 -w -ffp-contract=off -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -o "$W/gsstore_test" "$ROOT/tests/host/gsstore_test.c"
  later "$W/gsstore.log" "$W/gsstore_test"
  # 2026-11-14: the kept loads' whole compare backed off (gsimage.c ldback, config ldback=)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/ldback_test" \
      "$ROOT/tests/host/ldback_test.c" "$ROOT/host/null/gsimage.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" \
      "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" "$ROOT/host/port/canvas.c" -lpthread
  "$W/ldback_test" > "$W/ldback.log" || { cat "$W/ldback.log"; exit 1; }
  tail -n 1 "$W/ldback.log"
  # 2026-11-15: the disc's whole-request read against the kit's sector-at-a-time one (cd_image.c cdbulk)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/cdbulk_test" \
      "$ROOT/tests/host/cdbulk_test.c" "$ROOT/host/port/cd_image.c" "$ROOT/third_party/vita-port-kit/vita/runtime/discimage/vpk_discimage.c"
  "$W/cdbulk_test" "$W" > "$W/cdbulk.log" || { cat "$W/cdbulk.log"; exit 1; }
  tail -n 1 "$W/cdbulk.log"
  # the other store readers: menubg's backdrop colours, the half capture and the menu blur's empty
  # test, vm_lib's capture (session 104); --gc-sections keeps only what the four functions reach
  gcc -m32 -malign-double -std=gnu89 -O1 -w -fno-strict-aliasing -ffunction-sections -fdata-sections -DKH1_HOST \
      -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/src" -Wl,--gc-sections -o "$W/storeread_test" "$ROOT/tests/host/storeread_test.c" \
      "$ROOT/src/menu/menubg.c" "$ROOT/src/screen/capture.c" "$ROOT/src/gfx/sceneeff.c" "$ROOT/src/screen/screen.c" \
      "$ROOT/host/null/gsimage.c" "$ROOT/host/null/dmawalk.c" "$ROOT/host/port/natmap.c" "$ROOT/host/null/gsqueue.c" "$ROOT/tests/host/vu1_none.c" "$ROOT/host/null/gsregs.c" "$ROOT/host/null/gsmem.c" \
      "$ROOT/host/port/canvas.c" -lm
  "$W/storeread_test" > "$W/storeread.log" || { cat "$W/storeread.log"; exit 1; }
  tail -n 1 "$W/storeread.log"
  # #465: the menus' canvas-wide window fills (winpart.nostrict.c func_00205938 / func_00205e30) to the wide view's
  # edges (widemenu=1), a narrower window, the 4:3 view and widemenu=0 unchanged; --gc-sections keeps the two fills
  gcc -m32 -malign-double -std=gnu89 -O1 -w -fno-strict-aliasing -ffunction-sections -fdata-sections -DKH1_HOST \
      -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/src" -Wl,--gc-sections -o "$W/winfill_test" "$ROOT/tests/host/winfill_test.c" \
      "$ROOT/src/text/winpart.nostrict.c" -lm
  "$W/winfill_test" > "$W/winfill.log" || { cat "$W/winfill.log"; exit 1; }
  tail -n 1 "$W/winfill.log"
  # KH1_HOST_COUNTS's high-water marks (host/null/counts.c, session 96)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/counts_test" \
      "$ROOT/tests/host/counts_test.c" "$ROOT/host/null/counts.c"
  "$W/counts_test" > "$W/counts.log" || { cat "$W/counts.log"; exit 1; }
  tail -n 1 "$W/counts.log"
  # the null sound server (host/null/sound.c, session 86)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/sound_test" \
      "$ROOT/tests/host/sound_test.c" "$ROOT/host/null/sound.c"
  "$W/sound_test" > "$W/sound.log" || { cat "$W/sound.log"; exit 1; }
  tail -n 1 "$W/sound.log"
  # the sound transfers' count with the driver on its own thread, the boot's wait in forced orders (host/port/snd.c, #514)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -I"$ROOT/host/port" \
      -o "$W/sndcount_test" "$ROOT/tests/host/sndcount_test.c" "$ROOT/host/port/snd.c"
  "$W/sndcount_test" > "$W/sndcount.log" || { cat "$W/sndcount.log"; exit 1; }
  tail -n 1 "$W/sndcount.log"
  # the voice clips' streams through the SPU2 model, on the ARM mix and the DSP's stand-in (host/port/spu2.c, #469)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -fno-strict-aliasing -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" \
      -I"$ROOT/host/port" -o "$W/sndstream_test" "$ROOT/tests/host/sndstream_test.c" "$ROOT/tools/host/ngsstub.c" \
      "$ROOT/host/port/spu2.c"
  "$W/sndstream_test" > "$W/sndstream.log" || { cat "$W/sndstream.log"; exit 1; }
  tail -n 1 "$W/sndstream.log"
  # the null pad and its script (host/null/pad.c, session 87)
  gcc -m32 -malign-double -std=gnu89 -O1 -w -DKH1_HOST -I"$ROOT/include" -I"$ROOT/host/include" -o "$W/pad_test" \
      "$ROOT/tests/host/pad_test.c" "$ROOT/host/null/pad.c" -lm
  "$W/pad_test" "$W" > "$W/pad.log" 2>&1 || { cat "$W/pad.log"; exit 1; }
  tail -n 1 "$W/pad.log"
  # the camera matrices' C twin (host/port/view.c) against the original's func_00110618
  # (tools/host/viewcheck.py, session 91), only with the user's own ELF in the repo root
  ELF="$ROOT/$(cd "$ROOT" && python3 tools/kh1tool.py config target.elf)"
  if [[ -f "$ELF" ]]; then
    python3 -I "$ROOT/tools/host/viewcheck.py" --elf "$ELF" --round nearest > "$W/view.log" || { cat "$W/view.log"; exit 1; }
    grep -q 'worst 0 ulp$' "$W/view.log" || { echo "selftest: view.c is not bit-identical to func_00110618" >&2; cat "$W/view.log"; exit 1; }
    tail -n 1 "$W/view.log"
  else
    echo "selftest: no $(basename "$ELF"), viewcheck skipped"
  fi
else
  # session 140: a link that fails while gcc -m32 itself works is a broken test, not a missing compiler
  # (main's VU1 path once made this skip every host C test without a word)
  echo 'int main(void) { return 0; }' > "$W/m32main.c"
  if gcc -m32 -o "$W/m32main" "$W/m32main.c" 2> /dev/null; then
    echo "selftest: dmawalk_test does not build:" >&2; cat "$W/dmawalk_cc.log" >&2; exit 1
  fi
  echo "selftest: no gcc -m32, dmawalk_test skipped"
fi
# The full-screen packets' table against the ELF and the C (tools/host/fscheck.py, session 99), only with
# the user's own ELF in the repo root: every full-screen send is a fullscreen.c row, built from the view in C,
# or exempt; a table missing the stored frame's row fails, and so does the flash's 4:3 literal put back.
# Session 100: also the sceDmaSend / func_00237018 chains, and C rectangles holding both 4:3 edges.
ELF="$ROOT/$(cd "$ROOT" && python3 tools/kh1tool.py config target.elf)"
if [[ -f "$ELF" ]]; then
  python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" > "$W/fs.log" || { cat "$W/fs.log"; exit 1; }
  tail -n 1 "$W/fs.log"
  sed '/D_002B66B0, KH1_FS_X/d' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_missing.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --table "$W/fullscreen_missing.c" > "$W/fs_missing.log" ||
     ! grep -q 'D_002B66B0 .*no KH1_FS_X row' "$W/fs_missing.log"; then
    echo "selftest: fscheck missed a full-screen send left out of the table" >&2; cat "$W/fs_missing.log" >&2; exit 1
  fi
  mkdir -p "$W/fsneg/screen" && cp -r "$ROOT/src/." "$W/fsneg/"
  sedi 's/D_002A6970\[11\] = 0x18C000000 | PLAT_VIEW_GX1;/D_002A6970[11] = 0x18C009000;/' "$W/fsneg/screen/brightfade.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --src "$W/fsneg" > "$W/fs_neg.log" ||
     ! grep -q 'writes D_002A6970\[11\] = 0x18C009000: a 4:3 edge' "$W/fs_neg.log"; then
    echo "selftest: fscheck missed a full-screen pass written with a 4:3 edge" >&2; cat "$W/fs_neg.log" >&2; exit 1
  fi
  # session 100: the stored frame's path-2 send (frame.c func_001e05a8) left out of the table
  sed '/D_003DAF60, KH1_FS_X/d' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_missing2.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --table "$W/fullscreen_missing2.c" > "$W/fs_missing2.log" ||
     ! grep -q 'D_003DAF60 .*no KH1_FS_X row' "$W/fs_missing2.log"; then
    echo "selftest: fscheck missed the stored frame's func_001e05a8 send" >&2; cat "$W/fs_missing2.log" >&2; exit 1
  fi
  # #414: a packet a chain queues by reference (func_00106cd0: the underwater sway's copy of the target) left out of the
  # table, as before the fix, and its row with the offset the stretch keeps gone
  sed '/D_002A5CE0, KH1_FS_X/d' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_missing3.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --table "$W/fullscreen_missing3.c" > "$W/fs_missing3.log" ||
     ! grep -q 'D_002A5CE0 (func_001032b0, by reference): 16 full sprite.*no KH1_FS_X row with KH1_FS_REF' "$W/fs_missing3.log"; then
    echo "selftest: fscheck missed the sway's copy, queued by reference" >&2; cat "$W/fs_missing3.log" >&2; exit 1
  fi
  sed '/D_002A5CE0, KH1_FS_X/s/, -24 }/ }/' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_off.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --table "$W/fullscreen_off.c" > "$W/fs_off.log" ||
     ! grep -q 'D_002A5CE0 .*its row keeps an offset of 0 sixteenths, the packet has -24' "$W/fs_off.log"; then
    echo "selftest: fscheck missed a by-reference row's offset" >&2; cat "$W/fs_off.log" >&2; exit 1
  fi
  # #546: the same for a copy that is not queued by reference: the frame copy's row as it was before
  sed 's/"frame copy", 8 }/"frame copy" }/' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_off2.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --table "$W/fullscreen_off2.c" > "$W/fs_off2.log" ||
     ! grep -q 'D_002A6890 .*its row keeps an offset of 0 sixteenths, the packet has 8' "$W/fs_off2.log"; then
    echo "selftest: fscheck missed the frame copy's own half texel" >&2; cat "$W/fs_off2.log" >&2; exit 1
  fi
  # session 100: a full-screen rectangle built in C with both 4:3 edges (the menu background's gradient put back)
  mkdir -p "$W/fsneg2" && cp -r "$ROOT/src/." "$W/fsneg2/"
  sedi 's/PLAT_VIEW_GX0;/0x7000;/; s/PLAT_VIEW_GX1;/0x9000;/' "$W/fsneg2/menu/menubg.nostrict.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --src "$W/fsneg2" > "$W/fs_neg2.log" ||
     ! grep -q 'func_0020a9b0 writes both 4:3 edges' "$W/fs_neg2.log"; then
    echo "selftest: fscheck missed a full-screen rectangle built in C with the 4:3 edges" >&2; cat "$W/fs_neg2.log" >&2; exit 1
  fi
  # session 107: a send drawn past its frame's width under the wide view (the depth blur's capture made the
  # view's full width into its 512-wide buffer)
  mkdir -p "$W/fsneg3" && cp -r "$ROOT/src/." "$W/fsneg3/"
  sedi 's|XYZ(0x7000 + PLAT_VIEW_W16 / 2, 0x8000|XYZ(0x7000 + PLAT_VIEW_W16, 0x8000|' "$W/fsneg3/gfx/sceneeff.nostrict.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --src "$W/fsneg3" > "$W/fs_neg3.log" ||
     ! grep -q 'D_002A5A90 .*drawn past its frame.s width .*x 0.0 .. 677.6, FBW x 64 = 512' "$W/fs_neg3.log"; then
    echo "selftest: fscheck missed a send drawn past its frame's width" >&2; cat "$W/fs_neg3.log" >&2; exit 1
  fi
  # session 108: the blocks each FRAME send draws, against the PS2's and the memory map: with the menu capture's
  # and the depth blur's entries taken out of BLOCK_EXPECTED, the capture's wrap into 0x3900 and the blur's
  # capture over the off-screen buffer 0x3A00 both fail
  if python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import fscheck as f
del f.BLOCK_EXPECTED[("D_002B6760", "wide")], f.BLOCK_EXPECTED[("D_002A5620", 0x3A00)]
sys.argv = [sys.argv[0], "--elf", sys.argv[2]]; f.main()' "$ROOT/tools/host" "$ELF" > "$W/fs_neg4.log" ||
     ! grep -q 'D_002B6760 .*draws blocks 0x3900 .. 0x3924, .*past the PS2.s (0x3600 .. 0x38FF)' "$W/fs_neg4.log" ||
     ! grep -q 'D_002A5620 .*draws blocks 0x3A00 .*in off-screen buffer 0x3A00' "$W/fs_neg4.log"; then
    echo "selftest: fscheck missed a send drawing blocks past the PS2's or over a live buffer" >&2
    cat "$W/fs_neg4.log" >&2; exit 1
  fi
  # session 109: the render-to-texture sends from the C. With the window font's entries taken out, the eye
  # overlay (its tags finished by texspot's stores) and, when gcc -m32 builds tools/host/rtsends.c, the
  # 196 and 256 shadow windows fail; with texspot's tag stores gone the eye overlay is reported unwalked
  if python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import fscheck as f
del f.BLOCK_EXPECTED[("D_004F7820", 0x3D7C)], f.BLOCK_EXPECTED[("D_0035C4A0", 0x3D7C)]
sys.argv = [sys.argv[0], "--elf", sys.argv[2]]; f.main()' "$ROOT/tools/host" "$ELF" > "$W/fs_neg5.log" ||
     ! grep -q 'D_0035C4A0+D_0035C550 .*draws blocks 0x3D7C .. 0x3DFF in window font' "$W/fs_neg5.log" ||
     { grep -q 'run-time builds' "$W/fs_neg5.log" &&
       ! { grep -q 'D_004F7820\[1\] .*in window font' "$W/fs_neg5.log" &&
           grep -q 'D_004F7820\[2\] .*in window font' "$W/fs_neg5.log" &&
           ! grep -q 'D_004F7820\[0\]' "$W/fs_neg5.log"; }; }; then
    echo "selftest: fscheck missed a render-to-texture send over the window font" >&2; cat "$W/fs_neg5.log" >&2; exit 1
  fi
  mkdir -p "$W/fsneg6" && cp -r "$ROOT/src/." "$W/fsneg6/"
  sedi '/D_0035C550\.x3 = 112;/d' "$W/fsneg6/gfx/texspot.nostrict.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --src "$W/fsneg6" > "$W/fs_neg6.log" ||
     ! grep -q "D_0035C550's tag stores .* not found" "$W/fs_neg6.log"; then
    echo "selftest: fscheck missed the eye overlay's tag stores gone" >&2; cat "$W/fs_neg6.log" >&2; exit 1
  fi
  # session 110: the Z buffers the sends write and the textures they read. With the depth blur's wide Z entry
  # and (session 111) renderer B's step-2 upload before the callbacks taken out, the blur's capture writing Z
  # past the PS2's blocks and the eye overlay reading an image nothing in its picture uploaded both fail; with
  # the crossfade's ZBUF put back to 0 (session 112: `1UL << 32` was 0 under -m32), its Z in the display too
  # (when gcc -m32 builds rtsends.c)
  if python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import fscheck as f
del f.ZBLOCK_EXPECTED[("D_002A5620", "wide")]
f.STEP2_AFTER.clear()
sys.argv = [sys.argv[0], "--elf", sys.argv[2]]; f.main()' "$ROOT/tools/host" "$ELF" > "$W/fs_neg7.log" ||
     ! grep -q 'D_002A5620 .*its ZBUF draws blocks 0x0E80 .*past the PS2.s (0x0E00 .. 0x0E7F' "$W/fs_neg7.log" ||
     ! grep -q 'D_0035C4A0+D_0035C550 .*reads blocks 0x3600 .. 0x360F in texture slot' "$W/fs_neg7.log" ||
     ! grep -q 'D_0035C4A0+D_0035C550 .*its CLUT load reads blocks 0x3700 .. 0x3703 in texture slot' "$W/fs_neg7.log"; then
    echo "selftest: fscheck missed a Z write past the PS2's blocks or an unloaded texture or CLUT" >&2
    cat "$W/fs_neg7.log" >&2; exit 1
  fi
  sed 's/func_0011fb38(0x4e, 1ULL << 32, p);/func_0011fb38(0x4e, 0, p);/' "$ROOT/src/obj/objdraw.nostrict.c" > "$W/objdraw_z0.c"
  python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import fscheck as f
f.RT_SOURCES = tuple(sys.argv[3] if s.endswith("objdraw.nostrict.c") else s for s in f.RT_SOURCES)
sys.argv = [sys.argv[0], "--elf", sys.argv[2]]; f.main()' "$ROOT/tools/host" "$ELF" "$W/objdraw_z0.c" > "$W/fs_neg9.log" &&
     fs9=0 || fs9=$?
  # the crossfade is a run-time build: without gcc -m32 fscheck skips those (and exits 0), so key on its note
  if grep -q 'the run-time builders were not checked' "$W/fs_neg9.log"; then
    echo "selftest: no gcc -m32, fscheck's crossfade Z mutant skipped"
  elif [ "$fs9" = 0 ] || ! grep -q 'func_00135ed0\[64x64\] .*its ZBUF at 0x0000 is in display' "$W/fs_neg9.log"; then
    echo "selftest: fscheck missed the crossfade's Z in the display" >&2; cat "$W/fs_neg9.log" >&2; exit 1
  fi
  # session 112: the CLUT loads. Renderer B's step-2 TEX0 with CLD 0 (no load) leaves the eye overlay's first
  # sprite reading a CLUT nothing in its picture loads
  mkdir -p "$W/fsneg10" && cp -r "$ROOT/src/." "$W/fsneg10/"
  sedi 's/| 0x2006E00401313600ULL;/| 0x0006E00401313600ULL;/' "$W/fsneg10/model/mdlgs.nostrict.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --src "$W/fsneg10" > "$W/fs_neg10.log" ||
     ! grep -q 'D_0035C4A0+D_0035C550 .*reads the CLUT 0x3700 (CSA 0) that no TEX0 / TEX2 in its picture loads' "$W/fs_neg10.log"; then
    echo "selftest: fscheck missed a CLUT read nothing loaded" >&2; cat "$W/fs_neg10.log" >&2; exit 1
  fi
  # session 111: the stretched copies' sources. The menu blur's row without KH1_FS_UOWN (its capture's own
  # buffer read as a texture), the depth blur capture's with it (the 3D target read as a capture's buffer) and
  # the frame copy's without KH1_FS_U (its 32-texel strips of the target, under session 99's 255-texel test)
  sed 's/{ D_002A4B60, KH1_FS_U | KH1_FS_UOWN,/{ D_002A4B60, KH1_FS_U,/; s/{ D_002A5A90, KH1_FS_U,/{ D_002A5A90, KH1_FS_U | KH1_FS_UOWN,/
       s/{ D_002A6890, KH1_FS_X | KH1_FS_U,/{ D_002A6890, KH1_FS_X,/' "$ROOT/host/port/fullscreen.c" > "$W/fullscreen_src.c"
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --table "$W/fullscreen_src.c" > "$W/fs_neg8.log" ||
     ! grep -q 'D_002A4B60 .*reads TEX0 0x3600 TBW 4 .*a capture.s own buffer: KH1_FS_UOWN' "$W/fs_neg8.log" ||
     ! grep -q 'D_002A5A90 .*reads TEX0 0x1A00 .*under KH1_FS_UOWN: no capture.s own buffer (the 3D target)' "$W/fs_neg8.log" ||
     ! grep -q 'D_002A6890 .*copies the 3D target (u over 32 texels) and its row has no KH1_FS_U' "$W/fs_neg8.log"; then
    echo "selftest: fscheck missed a stretched copy reading the wrong buffer" >&2; cat "$W/fs_neg8.log" >&2; exit 1
  fi
  # session 116: render targets over a boot or load CLUT (clutupload's list). The HUD's boot rows moved from
  # 0x3FD8 into the off-screen buffer (0x3D00): the shadow windows' and the crossfade's targets now draw there
  mkdir -p "$W/fsneg11" && cp -r "$ROOT/src/." "$W/fsneg11/"
  sedi 's/PlatGsSetDefLoadImage(&li, 0x3FD8,/PlatGsSetDefLoadImage(\&li, 0x3D00,/' "$W/fsneg11/hud/hud.c"
  # (the shadow window is a run-time build: without gcc -m32 only the eye overlay's target, from the C, is checked)
  if python3 -I "$ROOT/tools/host/fscheck.py" --elf "$ELF" --src "$W/fsneg11" > "$W/fs_neg11.log" ||
     ! grep -q 'D_0035C4A0+D_0035C550 .*its FRAME draws blocks 0x3D00 .. 0x3D03 over the boot CLUT 0x3D00 (func_00239368)' "$W/fs_neg11.log" ||
     { ! grep -q 'the run-time builders were not checked' "$W/fs_neg11.log" &&
       ! grep -q 'D_004F7820\[2\] (run time): its FRAME draws blocks 0x3D00 .. 0x3D03 over the boot CLUT 0x3D00 (func_00239368)' "$W/fs_neg11.log"; }; then
    echo "selftest: fscheck missed a render target over a boot CLUT" >&2; cat "$W/fs_neg11.log" >&2; exit 1
  fi
else
  echo "selftest: no $(basename "$ELF"), fscheck skipped"
fi
# 2026-11-11 (native-plan stage 8 "What is left"): the sound's equality test.  A sound recording holds bytes of the
# user's disc (the driver, its waves), so none is in the repo: KH1_SNDREC=FILE[:FILE...] (the Vita's config.txt
# sndrec=1, or tools/host/sndplay.c's SNDPLAY_REC=) replays each through the driver and the mix with every switch and
# fails if any output differs from the plain C's; ARM NEON too when the cross gcc and qemu-arm are there.
# 2026-11-19 (#219): #216's exact bits 7 (128, silent voices skipped) and 8 (256, single-sum voices in 2 arrays) are
# checked alone, and 511:1 is the Vita's default (every bit, iopmem=1).
if [ -n "${KH1_SNDREC:-}" ] && [ -f "$ROOT/out/gen/iop_rec.c" ]; then
  SNDCC=(-std=gnu89 -O2 -w -fno-strict-aliasing -DKH1_HOST -DKH1_IOP_REC -I"$ROOT/include" -I"$ROOT/host/include"
         -I"$ROOT/host/port" -I"$ROOT/out/gen")
  SNDSRC=("$ROOT/tests/host/snd_test.c" "$ROOT/host/port/iop.c" "$ROOT/host/port/spu2.c")
  gcc "${SNDCC[@]}" -o "$W/snd_test" "${SNDSRC[@]}"
  IFS=: read -r -a SNDRECS <<< "$KH1_SNDREC"
  for r in "${SNDRECS[@]}"; do
    "$W/snd_test" "$r" 0:0 7:0 127:0 127:1 128:0 256:0 511:1 > "$W/snd.log" || { cat "$W/snd.log"; exit 1; }
    tail -n 1 "$W/snd.log"
  done
  if command -v arm-linux-gnueabihf-gcc > /dev/null && command -v qemu-arm > /dev/null; then
    arm-linux-gnueabihf-gcc "${SNDCC[@]}" -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -static -o "$W/snd_test_arm" "${SNDSRC[@]}"
    for r in "${SNDRECS[@]}"; do
      qemu-arm "$W/snd_test_arm" "$r" 0:0 7:0 127:0 127:1 128:0 256:0 511:1 > "$W/snd_arm.log" || { cat "$W/snd_arm.log"; exit 1; }
      tail -n 1 "$W/snd_arm.log"
    done
  fi
fi
later_wait
if [ -n "${HW_GAME_PID:-}" ]; then
  wait "$HW_GAME_PID" || { cat "$W/hw_game.log"; exit 1; }
  echo "hw_game_test: PASS (beside the rest)"
fi
if [ "$LINK" = 1 ]; then lo_say "PASS ($LINK_N gcc runs, every one built; no test run)"; trap - DEBUG
else echo "port selftest: PASS"; fi
