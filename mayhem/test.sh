#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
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

# Upstream's Catch2 suite (tests/*.cpp), built by mayhem/build.sh: matching-engine scenarios with
# asserted book volumes/levels/orders, MarketManager over tools/itch/sample.itch, and the ITCH
# parser's known message count (1563071) for the same file. The tests open
# ../tools/itch/sample.itch, so they run from build/ (one level below the repo root).
RUNNER="$SRC/build/mayhem-tests/cpptrader-tests"
if [ ! -x "$RUNNER" ]; then
  echo "test runner missing: $RUNNER (mayhem/build.sh should have built it)" >&2
  emit_ctrf "catch2" 0 1 0
  exit 1
fi

log=$(mktemp)
( cd "$SRC/build" && "$RUNNER" --order lex ) 2>&1 | tee "$log"
rc=${PIPESTATUS[0]}

total=0 passed=0 failed=0
if line=$(grep -E '^All tests passed \([0-9]+ assertions? in [0-9]+ test cases?\)' "$log" | tail -1); [ -n "$line" ]; then
  total=$(sed -E 's/.* in ([0-9]+) test case.*/\1/' <<<"$line"); passed=$total
elif line=$(grep -E '^test cases: ' "$log" | tail -1); [ -n "$line" ]; then
  total=$(sed -E 's/^test cases: *([0-9]+).*/\1/' <<<"$line")
  passed=$(grep -oE '[0-9]+ passed' <<<"$line" | grep -oE '[0-9]+' || echo 0)
  failed=$(grep -oE '[0-9]+ failed' <<<"$line" | grep -oE '[0-9]+' || echo 0)
fi
rm -f "$log"

# No summary (runner produced nothing), too few test cases, or a non-zero exit is a failure.
if [ "$total" -lt 18 ] || [ "$rc" -ne 0 ]; then
  [ "$failed" -gt 0 ] || failed=1
fi
emit_ctrf "catch2" "$passed" "$failed" 0
