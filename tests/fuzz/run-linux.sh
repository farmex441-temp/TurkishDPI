#!/usr/bin/env bash
# Builds the fuzz harnesses with clang (libFuzzer + AddressSanitizer + UBSan) and
# fuzzes every target marked "linux" in targets.txt for a bounded time. Used by
# the CI job "fuzz-linux"; also runs locally on Linux with clang.
#
#   bash tests/fuzz/run-linux.sh [seconds-per-target]     (default 60, clamped to 10..180)
#   CC=clang-18 bash tests/fuzz/run-linux.sh 30
#   ONLY="fuzz_desync fuzz_proto" bash tests/fuzz/run-linux.sh 30
#
# The seed corpus is generated (tests/fuzz/make_corpus.py), the working corpus
# lives in build/fuzz-linux/work/<target>; a crash writes its reproducer to
# build/fuzz-linux/artifacts/ and fails the script (exit 1). A failed
# FUZZ_CHECK (a violated invariant) counts as a crash.
set -uo pipefail

SECS="${1:-60}"
# bounded so a manual run cannot exceed the job's timeout (8 targets, shares add up to 5.85x)
case "$SECS" in ''|*[!0-9]*) SECS=60 ;; esac
[ "$SECS" -ge 10 ] || SECS=10
[ "$SECS" -le 180 ] || SECS=180
CC="${CC:-clang}"
OUT=build/fuzz-linux
ART="$OUT/artifacts"
ONLY="${ONLY:-}"
mkdir -p "$OUT" "$ART"

python3 tests/fuzz/make_corpus.py "$OUT/corpus" || { echo "::error::the seed corpus could not be generated"; exit 1; }
"$CC" --version | sed -n 1p

fail=0
ran=0
while IFS='|' read -r name srcs flags where maxlen share dict; do
  case "$name" in ''|'#'*) continue ;; esac
  [ "$where" = linux ] || continue
  if [ -n "$ONLY" ]; then case " $ONLY " in *" $name "*) ;; *) continue ;; esac; fi
  echo "== build $name"
  # word splitting of the source and flag lists is intended
  # shellcheck disable=SC2086
  if ! "$CC" -std=gnu11 -g -O1 -fno-omit-frame-pointer -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
       -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
       $flags -Itests/fuzz $srcs -o "$OUT/$name"; then
    echo "::error::$name failed to build"; fail=1; continue
  fi
  dictopt=""; [ -z "$dict" ] || dictopt="-dict=tests/fuzz/dict/$dict"
  t=$(( SECS * share / 100 )); [ "$t" -ge 5 ] || t=5
  mkdir -p "$OUT/work/$name"
  echo "== fuzz $name for ${t}s (max_len $maxlen)"
  "$OUT/$name" -max_total_time="$t" -max_len="$maxlen" $dictopt -print_final_stats=1 \
      -artifact_prefix="$ART/$name-" "$OUT/work/$name" "$OUT/corpus/$name" > "$OUT/$name.log" 2>&1
  rc=$?
  grep -E "^#[0-9]+\s+(DONE|INITED)|stat::(number_of_executed_units|average_exec_per_sec|new_units_added|peak_rss_mb)|ERROR|SUMMARY|FUZZ_CHECK|runtime error|crash-|Test unit written" "$OUT/$name.log" || true
  ran=$((ran + 1))
  if [ "$rc" -ne 0 ]; then
    echo "::error::$name: libFuzzer exit code $rc - a reproducer is in $ART (log: $OUT/$name.log)"
    tail -n 40 "$OUT/$name.log"
    fail=1
  fi
done < tests/fuzz/targets.txt

[ "$ran" -gt 0 ] || { echo "::error::no fuzz target ran"; exit 1; }
echo "fuzzed $ran target(s), failures: $fail"
exit "$fail"
