#!/usr/bin/env bash
#
# mayhem/build.sh — build CppTrader's fuzz harnesses and its Catch2 test suite.
#
# Upstream's CMake build needs gil-fetched modules (cmake scripts, CppCommon, Catch2, ...) in the
# gitignored modules/ dir. The Dockerfile caches pinned copies under /opt/toolchains/deps and this
# script compiles CppTrader's own sources (source/trader/**) directly against them:
#   build/mayhem-fuzz/   sanitized objects + fuzz binaries (bin/fuzz_*, bin/fuzz_*-standalone)
#   build/mayhem-tests/  cpptrader-tests (upstream tests/*.cpp), normal release flags
# build/ is gitignored by upstream, so `git clean -ffdX` removes it.
#
# NDEBUG: every assert() in CppTrader guards an input check that is immediately followed by the
# graceful error return (e.g. `assert(order found); if (not found) return ORDER_NOT_FOUND;`,
# `assert(size == 36); if (size != 36) return false;`). Upstream's Release build defines NDEBUG;
# fuzzing a debug build would stop on the first unknown order id or short ITCH message, so both
# builds use -DNDEBUG like upstream's Release configuration.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

DEPS=/opt/toolchains/deps
CPPCOMMON=$DEPS/cppcommon-b6b9927fc4cb3a7bcba499d7306961e720bdf59f
FMT=$DEPS/fmt-12.1.0
CATCH2=$DEPS/catch2-3.16.1
for d in "$CPPCOMMON/lib/libcppcommon.a" "$FMT/src/include" "$CATCH2/lib/libcatch2.a"; do
  [ -e "$d" ] || { echo "missing cached dependency: $d (built by mayhem/Dockerfile)" >&2; exit 1; }
done

cd "$SRC"
INC=(-I"$SRC/include" -I"$CPPCOMMON/src/include" -I"$FMT/src/include" -DFMT_HEADER_ONLY -DNDEBUG)
LIB_SRCS=(source/trader/matching/market_manager.cpp source/trader/matching/order.cpp
          source/trader/matching/order_book.cpp source/trader/providers/nasdaq/itch_handler.cpp)
LINK=("$CPPCOMMON/lib/libcppcommon.a" -luuid -lpthread -ldl -lm)

# compile <outdir> <flags...> -- <sources...>: one object per source, in parallel.
compile() {
  local out="$1"; shift
  local flags=(); while [ "$1" != "--" ]; do flags+=("$1"); shift; done; shift
  mkdir -p "$out"
  local s pids=()
  for s in "$@"; do
    "$CXX" "${flags[@]}" -c "$s" -o "$out/$(basename "$s" .cpp).o" & pids+=($!)
  done
  local p; for p in "${pids[@]}"; do wait "$p"; done
}

# 1) Fuzz build: CppTrader sources + harnesses with the sanitizers, DWARF 3.
# UBSan relaxation: -fno-sanitize=alignment only. MarketManager allocates every symbol, book,
# level and order from CppCommon's header-only PoolAllocator (memory/allocator_pool.inl), which
# carves FreeBlock headers at unaligned offsets (allocator_pool.inl:172), so the alignment check
# fires on every input before any CppTrader logic runs. ASan and the rest of UBSan stay halting.
# (The flag only appears when sanitizers are on, so an empty SANITIZER_FLAGS build stays clean.)
UB_RELAX=(); [ -z "$SANITIZER_FLAGS" ] || UB_RELAX=(-fno-sanitize=alignment)
FZ=build/mayhem-fuzz; BIN=$FZ/bin
FUZZ_FLAGS=(-std=c++20 -O1 $SANITIZER_FLAGS "${UB_RELAX[@]}" -fsanitize=fuzzer-no-link $DEBUG_FLAGS "${INC[@]}")
HARNESSES=(matching_engine itch_handler itch_market_manager)
compile "$FZ/lib" "${FUZZ_FLAGS[@]}" -- "${LIB_SRCS[@]}"
compile "$FZ/harness" "${FUZZ_FLAGS[@]}" -- $(for h in "${HARNESSES[@]}"; do echo "mayhem/harnesses/fuzz_$h.cpp"; done)
"$CXX" $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$FZ/harness/lsan_off.o"
"$CC" $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$FZ/standalone_main.o"
mkdir -p "$BIN"
for h in "${HARNESSES[@]}"; do
  objs=("$FZ/harness/fuzz_$h.o" "$FZ/harness/lsan_off.o" "$FZ"/lib/*.o)
  "$CXX" $SANITIZER_FLAGS "${UB_RELAX[@]}" $DEBUG_FLAGS $LIB_FUZZING_ENGINE "${objs[@]}" "${LINK[@]}" -o "$BIN/fuzz_$h"
  "$CXX" $SANITIZER_FLAGS "${UB_RELAX[@]}" $DEBUG_FLAGS "$FZ/standalone_main.o" "${objs[@]}" "${LINK[@]}" -o "$BIN/fuzz_$h-standalone"
done

# 2) Test build: upstream's Catch2 suite (tests/*.cpp) with release flags, no sanitizers.
TS=build/mayhem-tests
TEST_FLAGS=(-std=c++20 -O2 $COVERAGE_FLAGS "${INC[@]}" -I"$CATCH2/src/extras")
compile "$TS/obj" "${TEST_FLAGS[@]}" -- "${LIB_SRCS[@]}" tests/*.cpp
"$CXX" $COVERAGE_FLAGS "$TS"/obj/*.o "$CATCH2/lib/libcatch2.a" "${LINK[@]}" -o "$TS/cpptrader-tests"

ls -l "$BIN" "$TS/cpptrader-tests"
