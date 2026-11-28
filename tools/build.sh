#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Builds libfprint with only the elanmoc_legacy driver into build/ (or $1).
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build=${1:-$root/build}
shift || true

setup=(meson setup)
[[ -f $build/build.ninja ]] && setup+=(--reconfigure)

"${setup[@]}" "$build" "$root/libfprint" --prefix=/usr --libdir=lib \
  -Ddrivers=elanmoc_legacy -Ddoc=false -Dgtk-examples=false \
  -Dinstalled-tests=false -Dintrospection=false \
  -Dudev_hwdb=disabled -Dudev_rules=disabled "$@"
meson compile -C "$build"
