#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# remotefm1-host --inst-probe (src/main.c, inst.c): the instruments' probe in the real programs, the simulator's and the
# Move's: what it answers, and that it is before everything else in main: no port, no data folder, no threads, no file
# or device open but its pipe. The control: the same program started as a host, which does all of that, so each check
# can fail. In the build image, after make.   tests/inst_probe_test.sh
set -u
cd "$(dirname "$0")/.."
T=$(mktemp -d /tmp/instprobe.XXXXXX)
W=$(pwd)
SG=$W/build/fxmods/sound_generators
fail=0; checks=0
ok() { checks=$((checks + 1)); echo "  ok    $*"; }
bad() { checks=$((checks + 1)); fail=$((fail + 1)); echo "  FAIL  $*"; }
wait_for() {
    _n=$(( $1 * 10 )); shift
    while [ $_n -gt 0 ]; do eval "$1" && return 0; sleep 0.1; _n=$((_n - 1)); done; return 1
}
listens() { awk '$4 == "0A" { print $2 }' /proc/net/tcp /proc/net/tcp6 | grep -c ":$1\$"; }   # (a hex port)
# what a process has open that a probe must not: anything but its three standard ones, its pipe and the module itself
opened() {
    for f in /proc/"$1"/fd/*; do
        [ "${f##*/}" -le 3 ] 2>/dev/null && continue
        readlink "$f"
    done
}
threads() { ls /proc/"$1"/task | wc -l; }
echo "inst_probe_test"

# ---- the control: a host as it starts on the simulator
mkdir -p "$T/ctl" "$T/ctlsim"
TMPDIR=$T/ctl build/sim/remotefm1-host --sim-dir "$T/ctlsim" --firmwares build/fw --site build/site >"$T/ctl.log" 2>&1 &
P=$!
if wait_for 10 '[ "$(listens 1E32)" -gt 0 ] && [ -n "$(ls -A "$T/ctl")" ]'; then
    ok "the control: a host listens on 7730, makes its data folder ($(ls -A "$T/ctl" | tr '\n' ' ')), has $(threads $P) threads, $(opened $P | wc -l) more files"
    [ "$(threads $P)" -gt 1 ] && [ "$(opened $P | wc -l)" -gt 0 ] || bad "the control: its threads or files are not seen"
else bad "the control: no host ($(tail -2 "$T/ctl.log"))"; fi
kill $P; wait $P 2>/dev/null
[ "$(listens 1E32)" = 0 ] || bad "the control's port is still there"

for b in build/sim/remotefm1-host build/move/remotefm1-host; do
    # ---- a good module: passed, its findings on descriptor 3 only
    mkdir -p "$T/d" "$T/run"
    (cd "$T/run" && TMPDIR=$T/d HOME=$T/d "$W/$b" --inst-probe "$SG/testsine" "$SG/testsine/dsp.so" 3>"$T/out" >"$T/std" 2>"$T/err")
    rc=$?
    [ $rc = 0 ] && grep -q '^ok$' "$T/out" && grep -q '^state 1 ' "$T/out" && [ "$(tail -1 "$T/out")" = end ] && [ ! -s "$T/std" ] \
        && ok "$b: a good module passes ($(wc -l <"$T/out") lines)" || bad "$b: exit $rc: $(tail -3 "$T/out" | tr '\n' ' ') $(head -2 "$T/err")"
    [ -z "$(ls -A "$T/d")" ] && [ -z "$(ls -A "$T/run")" ] && ok "$b: no file made" || bad "$b: made $(ls -A "$T/d" "$T/run" | tr '\n' ' ')"
    # ---- one that hangs as it is made: looked at while it runs
    TMPDIR=$T/d HOME=$T/d "$b" --inst-probe "$SG/testhang" "$SG/testhang/dsp.so" 3>"$T/out" 2>"$T/err" &
    P=$!
    if wait_for 5 'grep -q "stage create" "$T/out"'; then
        sleep 0.5
        o=$(opened $P); n=$(threads $P); l=$(listens 1E32)
        [ "$n" = 1 ] && [ -z "$o" ] && [ "$l" = 0 ] && [ -z "$(ls -A "$T/d")" ] \
            && ok "$b: while it runs: one thread, no port, nothing open but its pipe, no data folder" \
            || bad "$b: $n threads, port $l, open: $o, files: $(ls -A "$T/d")"
    else bad "$b: it did not reach create ($(cat "$T/out" "$T/err"))"; fi
    kill -9 $P; wait $P 2>/dev/null
    # ---- a crash is the child's exit, never a host that starts; nor does a call with too few words start one
    "$b" --inst-probe "$SG/testcrash" "$SG/testcrash/dsp.so" 3>"$T/out" 2>/dev/null
    rc=$?
    [ $rc -gt 128 ] && ! grep -q '^ok$' "$T/out" && [ "$(tail -1 "$T/out")" = "stage create" ] \
        && ok "$b: one that crashes (exit $rc, at create)" || bad "$b: exit $rc: $(cat "$T/out")"
    for a in "" "$SG/testsine"; do
        TMPDIR=$T/d timeout 5 "$b" --inst-probe $a 3>"$T/out" >/dev/null 2>&1
        rc=$?
        [ $rc = 2 ] && [ -z "$(ls -A "$T/d")" ] && ok "$b: '--inst-probe $a': refused (exit 2), nothing started" || bad "$b: '--inst-probe $a': exit $rc"
    done
done
echo "inst_probe_test: $checks checks, $fail failed"
[ $fail = 0 ]
