#!/usr/bin/env bash
# mayhem/build.sh — build ppl.nn's fuzz harnesses (sanitized) and the pplnn CLI used by test.sh (normal flags).
# Air-gapped: every CMake FetchContent dependency is pre-fetched (pinned) by mayhem/Dockerfile into
# /opt/toolchains/deps/<name>-<version>/src; FETCHCONTENT_SOURCE_DIR_<NAME> points the build at it and
# FETCHCONTENT_FULLY_DISCONNECTED=ON turns downloads off. Re-runnable: both build dirs are reused.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
: "${PPLNN_DEPS:=/opt/toolchains/deps}"
export CC CXX

cd "$SRC"

DEPS_ARGS=(
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON
  -DFETCHCONTENT_SOURCE_DIR_HPCC="$PPLNN_DEPS/hpcc-dbb5f96a/src"
  -DFETCHCONTENT_SOURCE_DIR_PPLCOMMON="$PPLNN_DEPS/ppl.common-05877d8f/src"
  -DFETCHCONTENT_SOURCE_DIR_PPL.KERNEL.CPU="$PPLNN_DEPS/ppl.kernel.cpu-f12d4519/src"
  -DFETCHCONTENT_SOURCE_DIR_FLATBUFFERS="$PPLNN_DEPS/flatbuffers-2.0.8/src"
  -DFETCHCONTENT_SOURCE_DIR_PROTOBUF="$PPLNN_DEPS/protobuf-3.1.0/src"
  -DFETCHCONTENT_SOURCE_DIR_RAPIDJSON="$PPLNN_DEPS/rapidjson-06d58b9e/src"
  -DHPCC_DEPS_DIR="$SRC/mayhem/build-deps"
)

# 1) The test/oracle build: upstream's own top-level CMake + the pplnn CLI, NORMAL flags.
cmake -S "$SRC" -B "$SRC/mayhem/build-test" -DCMAKE_BUILD_TYPE=Release \
  -DPPLNN_USE_X86_64=ON -DPPLNN_ENABLE_ONNX_MODEL=ON -DPPLNN_ENABLE_PMX_MODEL=ON \
  -DPPLNN_BUILD_TESTS=OFF -DPPLNN_BUILD_SAMPLES=OFF -DPPLNN_INSTALL=OFF -DPPLNN_HOLD_DEPS=ON \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS" \
  -DCMAKE_EXE_LINKER_FLAGS="$COVERAGE_FLAGS" \
  "${DEPS_ARGS[@]}"
cmake --build "$SRC/mayhem/build-test" -j"$MAYHEM_JOBS" --target pplnn

# 2) The fuzz build: the whole project (ppl.nn + ppl.common + ppl.kernel.cpu, built from source in the
#    same CMake tree) with ASan+UBSan and DWARF 3; each harness linked twice (libFuzzer + standalone),
#    both with mayhem/lsan_off.cc (LeakSanitizer off at build time).
mkdir -p "$SRC/mayhem/build-fuzz"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$SRC/mayhem/build-fuzz/standalone_main.o"
# SanCov on the LIBRARY too (not only the harness TU): -fsanitize=fuzzer-no-link on every compile of the
# fuzz tree, unconditionally (also when SANITIZER_FLAGS is empty); -fsanitize=fuzzer only on the
# harness link (mayhem/fuzz/CMakeLists.txt).
FUZZ_COV_FLAGS="-fsanitize=fuzzer-no-link"
cmake -S "$SRC/mayhem/fuzz" -B "$SRC/mayhem/build-fuzz" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_FLAGS="$SANITIZER_FLAGS $FUZZ_COV_FLAGS $DEBUG_FLAGS" \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $FUZZ_COV_FLAGS $DEBUG_FLAGS" \
  -DCMAKE_C_FLAGS_RELWITHDEBINFO="-O1" -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1" \
  -DFUZZ_ENGINE_FLAGS="$LIB_FUZZING_ENGINE" \
  -DLSAN_OFF_SRC="$SRC/mayhem/lsan_off.cc" \
  -DSTANDALONE_MAIN_OBJ="$SRC/mayhem/build-fuzz/standalone_main.o" \
  "${DEPS_ARGS[@]}"
targets=(fuzz_onnx fuzz_pmx fuzz_quant_json)
build_targets=()
for t in "${targets[@]}"; do build_targets+=(--target "$t" --target "$t-standalone"); done
cmake --build "$SRC/mayhem/build-fuzz" -j"$MAYHEM_JOBS" "${build_targets[@]}"

for t in "${targets[@]}"; do
  install -m 0755 "$SRC/mayhem/build-fuzz/$t" "$SRC/$t"
  install -m 0755 "$SRC/mayhem/build-fuzz/$t-standalone" "$SRC/$t-standalone"
done
