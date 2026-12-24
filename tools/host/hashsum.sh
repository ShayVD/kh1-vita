#!/bin/bash
# usage: tools/host/hashsum.sh REF.log LOG...
#
# #238: one line per host run log (KH1_HOST_SUBHASH=1, KH1_HOST_GSQ_CHECK=N) for A/B and repeat checks: the
# submission hash, a digest of every GS digest line (state, memory, registers), a digest of the memory and register
# parts alone (the pixels and the register file), the count of digest lines, natmap's
# `pending` and both natsync lines' waits (#250), and the first digest frame that differs from REF.  Runs of one binary and
# flags should agree in every column; with KH1_HOST_NATSYNC=0 the threaded runs (KH1_HOST_GPUQ=1) can differ in
# the hash and `pending` while `memreg` still matches (docs/native-map-renderer.md, "Host runs and the GPU's
# progress").  Logs from before #493 have gsmem's counters in `state`, so there `all` differs too, and an old log's
# `all` never matches a new one's; the counters are in the digest line's `work` now, which this script leaves out.
ref=$1
shift
md() { if command -v md5 > /dev/null; then md5 -q; else md5sum | cut -d' ' -f1; fi; }
dg() { grep -oE 'gsq digest frame [0-9]+: state [0-9a-f]+, memory [0-9a-f]+, .*registers [0-9a-f]+' "$1"; }
mr() { dg "$1" | sed -E 's/state [0-9a-f]+, //'; }
for f in "$@"; do
    hash=$(grep -oE 'hash [0-9a-f]{8}$' "$f" | tail -1)
    pend=$(grep -oE 'pending [0-9]+;' "$f" | tail -1 | tr -d ';')
    # #250: both natsync lines (natmap's tests; natvb's and natobj's), as "natsync=1 natmap W(B) natvb W(B)": the
    # waits and, in brackets, those still behind after
    sync=$(grep -E 'natsync=[0-9]: [0-9]+ waits .* at nat(map|vb)' "$f" | tail -2 |
        sed -E 's/.*(natsync=[0-9]): ([0-9]+) waits .* at nat(map|vb)[^,]*, ([0-9]+) of them.*/\1 nat\3 \2(\4)/' |
        awk '{ if (NR == 1) printf "%s", $1; printf " %s %s", $2, $3 } END { if (NR) print "" }')
    diff1=$(diff <(dg "$ref") <(dg "$f") | grep '^>' | head -1 | grep -oE 'frame [0-9]+')
    echo "$(basename "$f" .log): ${hash:-no hash} all=$(dg "$f" | md | cut -c1-8) memreg=$(mr "$f" | md | cut -c1-8)" \
        "n=$(dg "$f" | wc -l | tr -d ' ') ${pend:-pending ?} ${sync:-natsync ?} first-diff: ${diff1:-none}"
done
