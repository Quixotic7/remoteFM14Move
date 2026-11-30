#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The images on disk (src/keep.c, src/storage.c): tests/inst_store_test.c in the build image (it needs build/fxmods'
# test instruments and build/gen: make), plain and with ASan + UBSan. Its file calls go through -Wl,--wrap.
#   tests/inst_store_test.sh [plain|asan-ubsan]
set -u
cd "$(dirname "$0")/.."
CS=third_party/rfm1cs-abletonmove
mkdir -p build/inst-test
CS_SRC="$CS/third_party/moveremote/host/mr_client.c $CS/third_party/moveremote/host/mr_gfx.c third_party/abletonmoveremote/common/font5x7.c"
for f in move screen v2 seq seq_ui project projfw fw session store speech takeover engine sampler kit looper instr; do
    CS_SRC="$CS_SRC $CS/src/$f.c"
done
SRC="tests/inst_store_test.c src/storage.c src/keep.c src/inst.c src/fx.c src/projmem.c src/memsnap.c src/minijson.c src/sha256.c"
INC="-Ibuild/gen -Isrc -Ithird_party/schwung-api -I$CS/include -I$CS/third_party/moveremote/include -Ibuild/gen/w2c -I/usr/src/wasm2c"
WRAP="-Wl,--wrap=rename,--wrap=unlink,--wrap=link,--wrap=write,--wrap=read,--wrap=open,--wrap=fsync,--wrap=fopen"
fail=0
run() {   # name, extra flags
    echo "== $1"
    if ! gcc -std=gnu11 -Wall -Wextra -Wno-format-truncation -Wno-array-parameter -O1 -g -rdynamic $INC $2 $WRAP \
            -o "build/inst-test/inst_store_test-$1" $SRC $CS_SRC -ldl -lm -lpthread; then
        echo "FAIL  $1: does not build"; fail=1; return
    fi
    ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "build/inst-test/inst_store_test-$1" 2>"build/inst-test/store-$1.log" \
        || { echo "FAIL  $1"; grep "ERROR: Addr\|runtime error" "build/inst-test/store-$1.log"; fail=1; }
}
for v in ${1:-plain asan-ubsan}; do
    case $v in
        plain) run plain "" ;;
        asan-ubsan) run asan-ubsan "-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined" ;;
    esac
done
if [ $fail -ne 0 ]; then echo "inst_store_test: FAILED"; exit 1; fi
echo "inst_store_test: ALL IMAGE TESTS PASSED"
