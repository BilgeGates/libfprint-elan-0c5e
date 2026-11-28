#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Offline checks: build, unit tests and formatting. No physical USB is used.
#   tools/test.sh             normal build
#   tools/test.sh --sanitize  ASan, UBSan and LeakSanitizer
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
src=$root/libfprint

if [[ ${1:-} == --sanitize ]]; then
  build=$root/build-sanitize
  "$root/tools/build.sh" "$build" -Db_sanitize=address,undefined -Db_lundef=false

  # A leak-free result only counts if the leak detector demonstrably works here.
  control=$(mktemp -d)
  trap 'rm -rf "$control"' EXIT
  printf '#include <stdlib.h>\nvoid *keep;\nint main (void) { keep = malloc (37); keep = 0; return 0; }\n' \
    >"$control/leak.c"
  cc -fsanitize=address -g "$control/leak.c" -o "$control/leak"
  if ASAN_OPTIONS=detect_leaks=1 "$control/leak" 2>/dev/null; then
    echo "LeakSanitizer does not work in this environment; refusing to report a leak-free run." >&2
    exit 1
  fi

  export ASAN_OPTIONS=detect_leaks=1:abort_on_error=1
  export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
else
  build=$root/build
  "$root/tools/build.sh" "$build"
fi

expected=(proto open verify enroll-delete suspend migrate)
registered=$(meson test -C "$build" --list --suite elanmoc_legacy 2>/dev/null | grep -c elanmoc-legacy- || true)
if ((registered != ${#expected[@]})); then
  echo "Expected ${#expected[@]} elanmoc_legacy test suites, found $registered." >&2
  exit 1
fi

meson test -C "$build" --suite unit-tests --print-errorlogs

cd "$src"
mapfile -t sources < <(ls libfprint/drivers/elanmoc_legacy/*.[ch] tests/elanmoc_legacy/*.[ch] \
  tools/*.c libfprint/fp-device.c tests/test-fpi-device.c)
uncrustify -c scripts/uncrustify.cfg -q --check "${sources[@]}" 2>/dev/null
echo "All offline checks passed."
