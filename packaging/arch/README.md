# Arch source recipe

Builds `libfprint-elan-0c5e`, at the version in PKGBUILD, with only the
`elanmoc_legacy` driver. Generate the source archive from the repository root, then build:

```sh
./tools/export-arch-source.py
cd packaging/arch
makepkg
```

Or place the `libfprint-elan-source.tar.gz` release asset here; its SHA256 must
match PKGBUILD.

`check()` runs every unit test without opening the sensor.
`libfprint-elan-0c5e.install` moves fprintd records to the new driver name when
upgrading from revision 7 or older, and reminds you to restart fprintd. It does
not touch PAM or the sensor. See [INSTALLATION.md](../../docs/INSTALLATION.md).

After changing the source, regenerate the archive, update `sha256sums` and run
`makepkg --printsrcinfo > .SRCINFO`. Do not commit archives or built packages.
