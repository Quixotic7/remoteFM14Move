#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# One .rfm1 -> a compiled firmware object for the Move (src/rfm1m.h), in the build image (docker/Dockerfile):
#   tools/build_fw.sh IN.rfm1 OUTDIR [WORKDIR]
# OUTDIR gets <id>-<version>.rfm1m (wasm2c 1.0.32's C plus fw/fwglue.c, -O2 -ffp-contract=off, a shared object),
# <id>-<version>.json ({"rfm1m":1, "file", "sha256" of the .rfm1, "arch", "wasm2c", "memory_pages" (its linear
# memory, 64 KiB pages: the host checks it fits before making an instance), "manifest": the .rfm1's own}) and
# <id>-<version>.licenses.txt (the .rfm1's credits and licence sections), and its skin's sections when it has one
# (RFM1-FORMAT.md section 8): <id>-<version>.rfm1skin (JSON), .rfm1skin.bg, .rfm1skin.bgl (the images).
set -eu
IN="$1"
OUT="$2"
WORK="${3:-build/w2c}"
CC="${CC:-gcc}"
INFO="${RFM1INFO:-build/tools/rfm1info}"
W2C_RT="${W2C_RT:-/usr/src/wasm2c}"
mkdir -p "$OUT" "$WORK"
"$INFO" "$IN" --check >/dev/null
ID=$("$INFO" "$IN" --field id)
# wasm2c's module name (its C names: Z_<mod>_...): the id when it is a C identifier, else "m" + the id with anything
# not [A-Za-z0-9_] as "_" (386DX's "386dx": wasm2c mangles a name that starts with a digit, and the Z_386dx_ names
# below would not exist). The id itself (RFM1M_ID, the file names) stays as it is
case "$ID" in
[A-Za-z_]*) MOD=$(printf '%s' "$ID" | tr -c 'A-Za-z0-9_' '_');;
*) MOD="m$(printf '%s' "$ID" | tr -c 'A-Za-z0-9_' '_')";;
esac
VER=$("$INFO" "$IN" --field version)
SHA=$(sha256sum "$IN" | cut -d' ' -f1)
BASE="$ID-$VER"
# (the C is kept per SHA: the same file is not translated twice)
W="$WORK/$SHA"
if [ ! -f "$W/done" ] || [ ! -f "$W/$MOD.c" ]; then
    mkdir -p "$W"
    wasm2c -n "$MOD" "$IN" -o "$W/$MOD.c"     # (and $MOD.h beside it)
    : > "$W/done"
fi
DIR=$(cd "$(dirname "$0")/.." && pwd)
# the import modules' instances instantiate takes, in wasm2c's order (fwglue.c RFM1M_INST_ARGS): WASI's, a
# Fantasy CFW's rfm1_host_1 (rfm1info --check allowed it: "virtual", "fs1" in "needs") and core 1's rfm1_cpu2_1;
# anything else: refused
PROTO=$(grep "^void Z_${MOD}_instantiate(" "$W/$MOD.h" | head -1)
[ -n "$PROTO" ] || { echo "build_fw: no Z_${MOD}_instantiate in $W/$ID.h" >&2; exit 1; }
ARGS=$(printf '%s' "$PROTO" | sed -e 's/^[^,)]*//' -e 's/);$//' \
    -e 's/struct Z_wasi_snapshot_preview1_instance_t\*/WASII/g' -e 's/struct Z_rfm1_host_1_instance_t\*/HOSTI/g' \
    -e 's/struct Z_rfm1_cpu2_1_instance_t\*/CPU2I/g' | tr -d ' ')
case "$ARGS" in *[!,A-Z0-9]*) echo "build_fw: $ID imports a module this host does not give: $PROTO" >&2; exit 1;; esac
# cpu2 (README "Threads"): a module that imports rfm1_cpu2_1 must export rfm1_c1_stack and rfm1_c1_call (fwglue.c
# RFM1M_CPU2: the host's core-1 thread runs its jobs on a twin instance). One that exports rfm1_cpu2 (FM1VST's shim,
# its docs/RFM1.md "cpu2": no import) and the two: RFM1M_CPU2_REC too (its table's run / wait entries are this host's);
# one that exports them in part runs as any module (its jobs inline)
CPU2=""
C1X=0
grep -q "Z_${MOD}Z_rfm1_c1_stack(" "$W/$MOD.h" && grep -q "Z_${MOD}Z_rfm1_c1_call(" "$W/$MOD.h" && C1X=1
case "$ARGS" in *CPU2I*)
    [ $C1X = 1 ] || { echo "build_fw: $ID imports rfm1_cpu2_1 but does not export rfm1_c1_stack and rfm1_c1_call" >&2; exit 1; }
    CPU2="-DRFM1M_CPU2";;
*)
    if [ $C1X = 1 ] && grep -q "Z_${MOD}Z_rfm1_cpu2(" "$W/$MOD.h" && grep -q "Z_${MOD}Z___indirect_function_table(" "$W/$MOD.h"; then
        CPU2="-DRFM1M_CPU2 -DRFM1M_CPU2_REC"
    fi;;
esac
# ain1 (VIRTUAL-CARTS.md 8): a module that exports rfm1_audio_in gets rfm1m_ain() (fwglue.c RFM1M_AIN1); others none
AIN=""
grep -q "Z_${MOD}Z_rfm1_audio_in(" "$W/$MOD.h" && AIN="-DRFM1M_AIN1"
# rd1 (FM1VST docs/RFM1.md "Readouts (rd1)"): a module that exports rfm1_readout gets rfm1m_rd1() (fwglue.c RFM1M_RD1)
grep -q "Z_${MOD}Z_rfm1_readout(" "$W/$MOD.h" && AIN="$AIN -DRFM1M_RD1"
# tk1, the Move takeover (FM1VST docs/RFM1-TAKEOVER.md): a module that exports rfm1_tk, rfm1_tk_input and
# rfm1_tk_state gets rfm1m_tk1() (fwglue.c RFM1M_TK1); one with some of them only: none (rfm1_check refuses it)
grep -q "Z_${MOD}Z_rfm1_tk(" "$W/$MOD.h" && grep -q "Z_${MOD}Z_rfm1_tk_input(" "$W/$MOD.h" \
    && grep -q "Z_${MOD}Z_rfm1_tk_state(" "$W/$MOD.h" && AIN="$AIN -DRFM1M_TK1"
# ep1, engine parameters (engine-params/SPEC.md): a module that exports rfm1_ep, rfm1_ep_set and rfm1_ep_watch gets
# rfm1m_ep1() (fwglue.c RFM1M_EP1); one with some of them only: none (rfm1_check refuses it)
grep -q "Z_${MOD}Z_rfm1_ep(" "$W/$MOD.h" && grep -q "Z_${MOD}Z_rfm1_ep_set(" "$W/$MOD.h" \
    && grep -q "Z_${MOD}Z_rfm1_ep_watch(" "$W/$MOD.h" && AIN="$AIN -DRFM1M_EP1"
PAGES=$(grep -o "wasm_rt_allocate_memory([^,]*, [0-9]*" "$W/$MOD.c" | head -1 | sed 's/.*, //')
# threads (tools/w2c_mt.sh fw): the object counts its call depth in the host's thread-local counter, so instances
# run on several threads at once, and rfm1m_caps says so (RFM1M_CAP_MT). The generated C is the same; only the
# header it is compiled against differs (made for this build: builds run in parallel)
MT="$WORK/rt-mt.$$"
"$DIR/tools/w2c_mt.sh" fw "$MT"
# a firmware GCC 12.2 (Debian 12's, aarch64) miscompiles at -O2: without the SLP vectoriser it is right (Volna 1.1's
# own check at start counted -1 for 1 and it stopped; wasm3 and V8 run the same .rfm1; without it fwrun's PCM is wasm3's)
OPT=""
case "$ID" in volna) OPT="-fno-tree-slp-vectorize";; esac
"$CC" -O2 $OPT -ffp-contract=off -fPIC -shared -fvisibility=hidden -w \
    -DWASM_RT_MEMCHECK_SIGNAL_HANDLER=0 -I"$MT" -I"$W2C_RT" -I"$W" -DRFM1M_MT=1 \
    -DMOD="$MOD" -DRFM1M_ID="\"$ID\"" -DRFM1M_SHA="\"$SHA\"" -DRFM1M_INST_ARGS="$ARGS" $AIN $CPU2 \
    "$DIR/fw/fwglue.c" "$W/$MOD.c" -o "$OUT/$BASE.rfm1m.tmp"
rm -f "$MT/wasm-rt.h"
rmdir "$MT"
mv "$OUT/$BASE.rfm1m.tmp" "$OUT/$BASE.rfm1m"
{
    printf '{\n  "rfm1m": 1,\n  "file": "%s",\n  "sha256": "%s",\n  "arch": "linux-%s",\n  "wasm2c": "%s",\n  "memory_pages": %s,\n  "manifest": ' \
        "$(basename "$IN")" "$SHA" "$(uname -m)" "$(wasm2c --version)" "${PAGES:-0}"
    "$INFO" "$IN" --manifest
    printf '\n}\n'
} > "$OUT/$BASE.json"
"$INFO" "$IN" --licenses "$OUT/$BASE.licenses.txt"
rm -f "$OUT/$BASE.rfm1skin" "$OUT/$BASE.rfm1skin.bg" "$OUT/$BASE.rfm1skin.bgl"
"$INFO" "$IN" --skin "$OUT/$BASE"
echo "$OUT/$BASE.rfm1m"
