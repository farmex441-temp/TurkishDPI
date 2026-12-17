#!/usr/bin/env bash
# Builds the unit tests with one compiler into one folder.
#   bash .github/scripts/build-tests.sh <compiler> <outdir> [extra compiler flags...]
# Used by the Windows "test" job (native gcc), by the Ubuntu "build" job
# (x86_64 and i686 MinGW cross compilers, -static) and by the Ubuntu sanitizer
# job (native gcc with -fsanitize), so every test is built the same way
# everywhere. To add a test, add one line to TESTS:
#
#   <exe name>|<sources>|<flags>|<libs>
#
#   sources  files after the test's own .c file (space separated)
#   flags    per-test compiler flags: -I..., -D... (may be empty)
#   libs     OPTIONAL fourth column, linked after the sources:
#              missing  -> the default libs (-lws2_32; TEST_LIBS overrides it)
#              "-"      -> no libs at all
#              other    -> exactly those, e.g. "-ladvapi32 -lshell32 -lole32 -luuid"
#   Example (a test that needs a define and its own list of Windows libs):
#     upd_swap_test|tests/upd_swap_test.c src/app/updpkg.c|-DUPD_TEST -Isrc/app -Isrc/engine -Itests|-ladvapi32 -lshell32 -lole32 -luuid -lws2_32
#
# Every test in the table is tried even after a compile error (one CI run shows
# all of them); the script then exits 1. <outdir>/EXPECTED lists the selected
# names, one per line, so a runner can check that none is missing.
#
# Environment:
#   WARN_FLAGS  warning policy (the workflow sets it; default below = the exe's)
#   TEST_ONLY   space separated exe names: build only those (the Linux
#               sanitizer job cannot build tests that include Windows headers)
#   TEST_LIBS   default libs for lines without a fourth column (set it empty
#               on Linux); TEST_EXT  output suffix (default .exe, empty on Linux)
#
# Tests that need special set-up (windivert_hash_test.c) or are manual tools
# (probe_test.c, hosts_test.c, uia_probe.c, doh_probe.c) are deliberately not in this list.
set -euo pipefail

CC="$1"; OUT="$2"; shift 2
CORE="src/engine/core/proto.c src/engine/core/tcpdpi.c src/engine/core/udpdpi.c src/engine/core/rawscope.c"
WARN="${WARN_FLAGS:--Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers}"
DEFLIBS="${TEST_LIBS--lws2_32}"
EXT="${TEST_EXT-.exe}"
ONLY="${TEST_ONLY:-}"

# No test exe may be named "*update*", "*install*", "*setup*" or "*patch*":
# Windows' installer detection makes an unmanifested 32-bit exe with such a
# name demand elevation (upd_swap_test is the updater's install test).
TESTS="
exclude_test|tests/exclude_test.c src/engine/exclude.c|-Isrc/engine
dns_test|tests/dns_test.c src/engine/dns.c|-Isrc/engine
diag_test|tests/diag_test.c src/app/diag.c|-Isrc/app
netkind_test|tests/netkind_test.c src/app/netkind.c|-Isrc/app|-
report_test|tests/report_test.c src/app/report.c src/app/netkind.c src/app/diag.c|-Isrc/app|-
updpkg_test|tests/updpkg_test.c src/app/updpkg.c|-Isrc/app -Itests
test_proto|tests/core/test_proto.c $CORE|-Isrc/engine/core
test_tcpdpi|tests/core/test_tcpdpi.c $CORE|-Isrc/engine/core
test_udpdpi|tests/core/test_udpdpi.c $CORE|-Isrc/engine/core
test_rawscope|tests/core/test_rawscope.c $CORE|-Isrc/engine/core
xlate_test|tests/xlate_test.c src/engine/core/tcpdpi.c|-Isrc/engine/core
upd_swap_test|tests/upd_swap_test.c src/app/updpkg.c src/app/updplan.c|-DUPD_TEST -Isrc/app -Isrc/engine -Itests|-ladvapi32 -lshell32 -lole32 -luuid -lws2_32
pieces_test|tests/pieces_test.c src/engine/core/tcpdpi.c src/engine/core/proto.c|-Isrc/engine/core|-
policy_test|tests/policy_test.c src/engine/policy.c src/engine/core/udpdpi.c|-Isrc/engine -Isrc/engine/core|-
desync_test|tests/desync_test.c src/engine/desync.c src/engine/core/tcpdpi.c src/engine/core/proto.c|-Isrc/engine -Isrc/engine/core|-
startplan_test|tests/startplan_test.c src/app/startplan.c|-Isrc/app|-
ctlrules_test|tests/ctlrules_test.c src/app/ctlrules.c|-Isrc/app|-
dnswire_test|tests/dnswire_test.c src/app/dnswire.c|-Isrc/app|-
probe_loop_test|tests/probe_loop_test.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c src/app/netkind.c|-Isrc/app -Isrc/engine|-lws2_32 -ladvapi32
learn_test|tests/learn_test.c src/app/learn.c|-Isrc/app|-
decide_test|tests/decide_test.c src/engine/decide.c src/engine/desync.c src/engine/policy.c $CORE|-Isrc/engine -Isrc/engine/core|-
presets_test|tests/presets_test.c src/engine/engine_args.c src/engine/policy.c src/engine/filtercase.c src/engine/decide.c src/engine/desync.c $CORE|-Isrc/engine -Isrc/engine/core -Isrc/app -Itests
engproc_test|tests/engproc_test.c src/app/statsline.c|-Isrc/app -Isrc/engine|-ladvapi32
pfcopy_test|tests/pfcopy_test.c src/app/updpkg.c src/app/updplan.c|-DUPD_TEST -Isrc/app -Isrc/engine -Itests|-ladvapi32 -lshell32 -lole32 -luuid -lws2_32
tray_test|tests/tray_test.c|-Isrc/app|-
updplan_test|tests/updplan_test.c src/app/updplan.c src/app/updpkg.c|-Isrc/app|-
upd_stage_test|tests/upd_stage_test.c src/app/updpkg.c src/app/updplan.c|-DUPD_TEST -Isrc/app -Isrc/engine -Itests|-ladvapi32 -lshell32 -lole32 -luuid -lws2_32
handover_test|tests/handover_test.c src/app/handover.c|-Isrc/app|-
uictl_test|tests/uictl_test.c|-Isrc/app|-
netgate_test|tests/netgate_test.c src/app/netgate.c src/app/netkind.c|-Isrc/app|-
evline_test|tests/evline_test.c src/app/evline.c|-Isrc/app|-
statsline_test|tests/statsline_test.c src/app/statsline.c|-Isrc/app|-
motion_test|tests/motion_test.c src/app/motion.c|-Isrc/app|-
uihome_test|tests/uihome_test.c src/app/uihome.c|-Isrc/app|-
uidetails_test|tests/uidetails_test.c src/app/uidetails.c src/app/uihome.c|-Isrc/app|-
uisite_test|tests/uisite_test.c src/app/uisite.c src/app/uihome.c src/app/dnswire.c|-Isrc/app|-
uisettings_test|tests/uisettings_test.c src/app/uisettings.c src/app/uidetails.c src/app/uihome.c|-Isrc/app|-
m1_test|tests/m1_test.c src/app/dohm.c src/app/dnswire.c|-Isrc/app -Itests|-
dohreq_test|tests/dohreq_test.c src/app/dohreq.c src/app/dohm.c src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c src/app/netkind.c|-Isrc/app -Isrc/engine -DDOHREQ_TEST_HOOKS|-lws2_32 -ladvapi32
reach_test|tests/reach_test.c src/app/reach.c|-Isrc/app|-
"

mkdir -p "$OUT"
: > "$OUT/EXPECTED"   # names of the tests that must exist here; callers run exactly these
built=0
failed=""
while IFS='|' read -r name srcs flags libs; do
  [ -n "$name" ] || continue
  if [ -n "$ONLY" ]; then
    case " $ONLY " in *" $name "*) ;; *) continue ;; esac
  fi
  if [ -z "${libs+x}" ] || [ -z "$libs" ]; then libs="$DEFLIBS"; fi
  [ "$libs" = "-" ] && libs=""
  echo "== $name"
  echo "$name" >> "$OUT/EXPECTED"
  # Keep going after a compile error so one CI run shows every failing test.
  # word splitting of the source, flag and library lists is intended
  # shellcheck disable=SC2086
  if "$CC" -O2 $WARN $flags "$@" $srcs $libs -o "$OUT/$name$EXT"; then
    built=$((built + 1))
  else
    echo "::error::$name failed to compile"
    failed="$failed $name"
  fi
done <<< "$TESTS"
echo "built $built test(s) into $OUT"
if [ -n "$failed" ]; then
  echo "::error::failed to compile:$failed"
  exit 1
fi
if [ -n "$ONLY" ]; then
  for n in $ONLY; do
    case "$TESTS" in *"
$n|"*) ;; *) echo "TEST_ONLY names an unknown test: $n" >&2; exit 1 ;; esac
  done
fi
[ "$built" -gt 0 ]
