#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Fuzzes the elanmoc_legacy protocol parsers with libFuzzer, ASan and UBSan.
#   tools/fuzz.sh [SECONDS]   (default 600)
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
src=$root/libfprint
build=$root/build
out=$root/build-fuzz
seconds=${1:-600}

"$root/tools/build.sh" "$build" >/dev/null
mkdir -p "$out/corpus"

# shellcheck disable=SC2046
clang -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all \
  -Wall -Wextra -Wno-unused-parameter \
  -I"$src/libfprint" -I"$build/libfprint" $(pkg-config --cflags glib-2.0 gio-2.0 gusb) \
  "$root/tests/fuzz/fuzz-proto.c" "$src/libfprint/drivers/elanmoc_legacy/elanmoc_legacy_proto.c" \
  -L"$build/libfprint" -lfprint-2 -Wl,-rpath,"$build/libfprint" $(pkg-config --libs glib-2.0) \
  -o "$out/fuzz-proto"

# Seeds: well-formed replies and identities, so the fuzzer starts deep in the parsers.
python3 - "$out/corpus" <<'PY'
import sys, pathlib
d = pathlib.Path(sys.argv[1])
uid = b"FP1-20261128-7-1A2B3C4D-tester"
body = bytes(4) + bytes([len(uid)]) + uid
seeds = {
    "ready": b"\x40\x03", "ack": b"\x40\x00", "firmware": b"\x30\x14",
    "dimensions": b"\x4f\x00\x4f\x00", "count": b"\x40\x02", "match": b"\x40\x01",
    "no-match": b"\x40\xfd", "center": b"\x40\x42", "not-found": b"\x40\xfe",
    "info71": b"\x40\x00" + body + bytes(71 - 2 - len(body)),
    "info64": b"\x40\x00" + body + bytes(64 - 2 - len(body)),
    "uid": uid, "uid-nobody": b"FP1-00000000-0-00000000-nobody",
}
for name, data in seeds.items():
    (d / name).write_bytes(data)
PY

ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 "$out/fuzz-proto" \
  -max_total_time="$seconds" -max_len=256 -print_final_stats=1 "$out/corpus"
