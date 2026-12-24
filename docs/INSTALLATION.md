# Installation and use

This release supports one sensor, with firmware `3014` or `0302`. Check `lsusb -d 04f3:0c5e`
first; a matching laptop model name is not enough. The library is built with
only the `elanmoc_legacy` driver, so replacing the distribution package also
removes support for every other fingerprint reader.

## Arch Linux

Build as an ordinary user:

```sh
./tools/export-arch-source.py
cd packaging/arch
makepkg
```

Building runs the offline tests and does not install anything. To install,
close fingerprint settings and run:

```sh
sudo pacman -U ./libfprint-elan-0c5e-*-x86_64.pkg.tar.zst
sudo systemctl restart fprintd.service
```

pacman asks to replace `libfprint` on a first install.

## Upgrading from 0.1.x

Up to 0.1.x the sensor was driven by a patched `elanmoc` driver, and fprintd
stored its records under that name. From 0.2.0 the driver is `elanmoc_legacy`,
so the records must move:

```text
/var/lib/fprint/<user>/elanmoc/<device>/<finger>
                     → elanmoc_legacy/<device>/<finger>
```

The Arch package does this on upgrade from revision 7 or older. The prints on
the sensor stay as they are, so no new enrollment is needed. The old files are
kept, so downgrading to 0.1.x still works.

To run it by hand, for example on another distribution:

```sh
sudo systemctl stop fprintd.service
sudo /usr/lib/libfprint/elanmoc-legacy-migrate --dry-run
sudo /usr/lib/libfprint/elanmoc-legacy-migrate
sudo systemctl start fprintd.service
```

The path depends on the distribution's `libexecdir`, for example
`/usr/libexec/libfprint/`. The tool skips records that are not `FP1-` on-sensor
prints and never overwrites a different existing record; skipped files are
listed and the exit status is 1. Running it again is safe.

## Enroll and verify

Use KDE's fingerprint settings, or as your user:

```sh
fprintd-enroll -f right-index-finger
fprintd-list "$(id -un)"
fprintd-verify -f right-index-finger "$(id -un)"
```

A successful verification ends with `verify-match (done)`. Lift and place the
same finger again between the nine enrollment stages. Keep your password.

Removing a finger now also deletes its template from the sensor. If no user on
the system has a stored print, fprintd clears the whole sensor before the next
enrollment; this also removes templates that earlier versions left behind.

**Dual boot:** that clear also erases fingerprints enrolled in Windows on the
same sensor. If you use Windows Hello, enroll on Linux only while another user
already has a stored print, or enroll again in Windows afterwards.

Windows records, and Linux records whose host files were lost, cannot be
imported: the firmware does not list stored prints reliably.

## Initial login versus lock screen

Enrolling a finger does not enable it for every login service. On the tested
machine SDDM uses the password and KDE screen unlock uses fingerprint; see
[LOGIN.md](LOGIN.md). This package does not change PAM.

## Rollback

Reinstall the distribution's `libfprint` with pacman and restart fprintd. To go
back to 0.1.x, install its package; the old records are still in place. Neither
restores prints deleted from the sensor.

If enrollment or deletion fails, stop and report the sanitized error. Do not
erase the sensor as a retry strategy.

## Other distributions

See [BUILDING.md](BUILDING.md). Builds on Debian, Ubuntu and Fedora are not
validated. Do not install the Arch package there, and do not copy a built
library over files managed by the package manager.
