#!/bin/bash -eu
# Builds the fuzzers in this directory. No autotools needed.
#
#   ./build.sh [fuzz|asan|msan|cov]     (default: asan)
#
#   fuzz  libFuzzer only, the fastest way to grow a corpus
#   asan  libFuzzer + AddressSanitizer + UndefinedBehaviorSanitizer
#   msan  libFuzzer + MemorySanitizer
#   cov   clang source-based coverage, for llvm-cov reports
#
# Binaries go to $OUT (default: ./out/<mode>).
#
# Under OSS-Fuzz, $CC, $CFLAGS, $LIB_FUZZING_ENGINE and $OUT are already set:
# run this with no arguments and they are used as they are.

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MSPACK="$HERE/../../mspack"
FUZZERS="cabd cabd_multi chmd szddd kwajd oabd lzxd qtmd mszipd lzssd"

if [ -n "${LIB_FUZZING_ENGINE:-}" ]; then
    LINK="$LIB_FUZZING_ENGINE"
else
    MODE="${1:-asan}"
    CC="${CC:-clang}"
    OUT="${OUT:-$HERE/out/$MODE}"
    LINK="-fsanitize=fuzzer"
    case "$MODE" in
    fuzz) CFLAGS="-g -O1 -fsanitize=fuzzer-no-link" ;;
    asan) CFLAGS="-g -O1 -fno-omit-frame-pointer -fno-sanitize-recover=undefined"
          CFLAGS="$CFLAGS -fsanitize=fuzzer-no-link,address,undefined" ;;
    msan) CFLAGS="-g -O1 -fno-omit-frame-pointer -fsanitize-memory-track-origins"
          CFLAGS="$CFLAGS -fsanitize=fuzzer-no-link,memory" ;;
    cov)  CFLAGS="-g -O1 -fprofile-instr-generate -fcoverage-mapping"
          CFLAGS="$CFLAGS -fsanitize=fuzzer-no-link" ;;
    *)    sed -n 2,14p "$0"; exit 1 ;;
    esac
fi

# what ./configure would work out on a 64-bit system with large file support.
# FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION turns off the CAB and OAB checksums.
DEFS="-DHAVE_INTTYPES_H=1 -DHAVE_LIMITS_H=1 -DHAVE_TOWLOWER=1 -DHAVE_FSEEKO=1"
DEFS="$DEFS -DSIZEOF_OFF_T=8 -D_FILE_OFFSET_BITS=64"
DEFS="$DEFS -DFUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION"

mkdir -p "$OUT/obj"
OBJS=""
for c in "$MSPACK"/*.c; do
    [ "$(basename "$c")" = debug.c ] && continue
    o="$OUT/obj/$(basename "${c%.c}").o"
    $CC $CFLAGS $DEFS -I"$MSPACK" -c "$c" -o "$o"
    OBJS="$OBJS $o"
done
for f in $FUZZERS; do
    $CC $CFLAGS $DEFS -I"$MSPACK" "$HERE/fuzz_$f.c" $OBJS $LINK -o "$OUT/fuzz_$f"
    cp "$HERE/mspack.dict" "$OUT/fuzz_$f.dict"
done
echo "built in $OUT: $(cd "$OUT" && ls fuzz_* | grep -v '\.dict$' | tr '\n' ' ')"
