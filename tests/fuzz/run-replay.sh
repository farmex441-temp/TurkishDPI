#!/usr/bin/env bash
# Builds every "linux" harness of targets.txt WITHOUT libFuzzer - the replay
# driver (tests/fuzz/replay.c) with plain gcc and AddressSanitizer + UBSan - and
# runs it over the generated seed corpus. Proves that the harnesses and the
# replay driver build with an ordinary compiler and that the seeds pass.
#
#   bash tests/fuzz/run-replay.sh            (CC=gcc by default; CI job "fuzz-linux")
set -uo pipefail

CC="${CC:-gcc}"
OUT=build/fuzz-replay
mkdir -p "$OUT"
python3 tests/fuzz/make_corpus.py "$OUT/corpus" || { echo "::error::the seed corpus could not be generated"; exit 1; }
"$CC" --version | sed -n 1p

fail=0
ran=0
while IFS='|' read -r name srcs flags where maxlen share dict; do
  case "$name" in ''|'#'*) continue ;; esac
  [ "$where" = linux ] || continue
  echo "== replay $name"
  # word splitting of the source and flag lists is intended
  # shellcheck disable=SC2086
  if ! "$CC" -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
       -fsanitize=address,undefined -fno-sanitize-recover=undefined \
       $flags -Itests/fuzz tests/fuzz/replay.c $srcs -o "$OUT/$name"; then
    echo "::error::$name failed to build with $CC"; fail=1; continue
  fi
  ran=$((ran + 1))
  "$OUT/$name" "$OUT/corpus/$name" || { echo "::error::$name: a seed failed (see above)"; fail=1; }
done < tests/fuzz/targets.txt

[ "$ran" -gt 0 ] || { echo "::error::no target built"; exit 1; }
echo "replayed $ran target(s), failures: $fail"
exit "$fail"
