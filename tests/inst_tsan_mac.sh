#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# tests/inst_test.c under ThreadSanitizer, natively on the Mac (clang): src/inst.c, src/fx.c and OUR OWN test
# instruments only (tests/fxmods/sound_generators; never anyone else's module: those only run in an offline
# container). In the build image TSan cannot start: it must turn address randomization off (personality), which
# Docker's seccomp does not allow, and the container is not relaxed for a test.
# What it does not cover: the Linux-only parts (the module threads' scheduling and affinity, the priority-inheriting
# mutex, the real sem_t, closefrom in the probe's child).   tests/inst_tsan_mac.sh [extra flags: "" no TSan]
set -u
cd "$(dirname "$0")/.."
[ "$(uname)" = Darwin ] || { echo "inst_tsan_mac: on the Mac only"; exit 1; }
F=${1--fsanitize=thread}
O=build/inst-tsan
CS=third_party/rfm1cs-abletonmove
mkdir -p $O
for d in testsine testcrash testhang testhog testbare testpars testdyn testpoly testfool testend testpads testlossy testshift testold; do
    mkdir -p "$O/mods/sound_generators/$d"
    cp "tests/fxmods/sound_generators/$d/module.json" "$O/mods/sound_generators/$d/"
    clang -O1 -g $F -shared -w -Ithird_party/schwung-api -o "$O/mods/sound_generators/$d/dsp.so" \
        "tests/fxmods/sound_generators/$d/$d.c" || exit 1
done
clang -std=gnu11 -O1 -g $F -Wall -Wextra -Wno-unused-function -include tests/mac_compat.h '-DPROBE_EXE=mc_exe()' \
    '-DMODS="build/inst-tsan/mods"' -Isrc -Ithird_party/schwung-api -I$CS/include -I$CS/third_party/moveremote/include \
    -o $O/inst_test tests/inst_test.c src/inst.c src/fx.c src/minijson.c || exit 1
TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1:abort_on_error=0 $O/inst_test
