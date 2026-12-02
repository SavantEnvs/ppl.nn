#!/usr/bin/env bash
# mayhem/test.sh — known-answer inference tests on upstream's own test models (tests/testdata/*.onnx),
# run through the pplnn CLI that mayhem/build.sh built with normal flags (mayhem/build-test/tools/pplnn).
# The model inputs get fixed shapes (--in-shapes; mnasnet has dynamic H/W). pplnn fills inputs from a default-seeded std::default_random_engine, so inputs are deterministic; each
# saved output tensor is compared element-wise (abs tol 1e-3) with the committed golden output in
# mayhem/testdata/golden/, once on the forced SSE kernels and once on the host's best ISA (FMA/AVX512).
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

PPLNN="$SRC/mayhem/build-test/tools/pplnn"
if [ ! -x "$PPLNN" ]; then
  echo "missing $PPLNN — mayhem/build.sh did not build it" >&2
  emit_ctrf "pplnn-known-answer" 0 1
  exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/pplnn-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
passed=0; failed=0

# run_case <name> <model> <output tensor name> <extra pplnn flags...>
run_case() {
  local name="$1" model="$2" out="$3"; shift 3
  local d="$work/$name"; mkdir -p "$d"
  if ! (cd "$d" && "$PPLNN" --use-x86 --onnx-model "$SRC/tests/testdata/$model.onnx" --save-outputs "$@" >"$d/log" 2>&1); then
    echo "FAIL $name: pplnn exited non-zero"; tail -5 "$d/log"; failed=$((failed+1)); return
  fi
  if python3 -I - "$d/pplnn_output-$out.dat" "$SRC/mayhem/testdata/golden/$model-pplnn_output-$out.dat" <<'PY'
import struct, sys
got, want = (open(p, "rb").read() for p in sys.argv[1:3])
if len(got) != len(want) or len(want) == 0:
    sys.exit("size mismatch: got %d bytes, want %d" % (len(got), len(want)))
n = len(want) // 4
g, w = struct.unpack("<%df" % n, got), struct.unpack("<%df" % n, want)
bad = [i for i in range(n) if not abs(g[i] - w[i]) <= 1e-3]
if bad:
    sys.exit("%d/%d elements differ, first at %d: got %r want %r" % (len(bad), n, bad[0], g[bad[0]], w[bad[0]]))
PY
  then echo "PASS $name"; passed=$((passed+1))
  else echo "FAIL $name"; failed=$((failed+1)); fi
}

run_case conv-sse        conv       5     --disable-avx512 --disable-avx-fma3
run_case mnasnet-sse     mnasnet0_5 probs --in-shapes 1_3_224_224 --disable-avx512 --disable-avx-fma3
run_case conv-native     conv       5
run_case mnasnet-native  mnasnet0_5 probs --in-shapes 1_3_224_224
run_case conv-nofusion   conv       5     --disable-graph-fusion --disable-avx512 --disable-avx-fma3
run_case mnasnet-nofusion mnasnet0_5 probs --in-shapes 1_3_224_224 --disable-graph-fusion

emit_ctrf "pplnn-known-answer" "$passed" "$failed"
