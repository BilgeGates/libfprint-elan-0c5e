# Building

The bundled `libfprint/` tree is self-contained. `tools/build.sh` configures
`build/` with only the `elanmoc_legacy` driver and without documentation,
introspection, GTK examples, installed tests or udev files. It installs nothing.

Requirements: a C compiler, Python 3, Meson ≥ 0.62, Ninja, pkg-config,
GLib ≥ 2.68, GUsb ≥ 0.4 and libusb headers. The tests also need JSON-GLib; the
format check needs uncrustify; `--sanitize` needs ASan/UBSan support.

```sh
./tools/build.sh             # build only
./tools/test.sh              # build, all unit tests, format check
./tools/test.sh --sanitize   # the same under ASan, UBSan and LeakSanitizer
```

`tools/test.sh` fails if any of the six `elanmoc_legacy` suites is missing, so
a build without JSON-GLib cannot pass by skipping them.

The library is `build/libfprint/libfprint-2.so.2` and the migration tool is
`build/tools/elanmoc-legacy-migrate`.

## Arch package

```sh
./tools/export-arch-source.py
cd packaging/arch
makepkg
```

`export-arch-source.py` writes a reproducible archive of `libfprint/`; two
exports of the same tree have the same SHA256. After changing the source,
regenerate it, update `sha256sums` in PKGBUILD and run
`makepkg --printsrcinfo > .SRCINFO`. `check()` runs every unit test.

## Patches

`patches/` holds the same change as three patches against the upstream commit
in NOTICE.md; see [patches/README.md](../patches/README.md).

## Release exports

`tools/make-source-release.py OUTPUT_DIRECTORY` checks every file against
`checksums.sha256` and creates a source tarball, the combined patch, the Arch
source archive and `SHA256SUMS`. It does not use git, the network or the
sensor, and signs nothing.

## Other distributions

Install the equivalent development packages and use the same Meson build.
No other distribution is validated.
