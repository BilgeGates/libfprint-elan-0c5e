# libfprint-elan-0c5e

libfprint driver for the **ELAN USB `04f3:0c5e` fingerprint sensor, firmware
`3014`**, tested on an **HP ProBook 450 G8 running Arch Linux**.

**Version 0.2.4.** A community driver built on libfprint, not an official HP or
upstream libfprint release. Matching runs in the sensor's firmware; no Windows
driver is needed.

[Build](docs/BUILDING.md) · [Install](docs/INSTALLATION.md) · [Architecture](docs/ARCHITECTURE.md) · [Test results](docs/TESTING.md) · [Protocol](docs/PROTOCOL.md) · [Security audit](docs/SECURITY-AUDIT.md)

## Compatibility

| Component | Tested configuration |
| --- | --- |
| Laptop | HP ProBook 450 G8 |
| Sensor | USB `04f3:0c5e`, firmware `3014`, 79×79 |
| System | Arch Linux x86_64 |
| Integration | libfprint 1.94.100, fprintd 1.94.5, KDE Plasma |

Firmware `0302` works too: a user tested it on another HP ProBook 450 G8 with
Ubuntu 26.04 and fprintd 1.94.5, see [Test results](docs/TESTING.md).

Check `lsusb -d 04f3:0c5e` before installing. Other hardware, firmware and
distributions are untested. The package replaces the distribution's libfprint
and contains only this driver.

## What it does

- Initializes the sensor after a USB reset and checks firmware and sensor size.
- Enrolls in nine stages, verifies and identifies, and deletes one print by its
  identity. A match counts only if the identity read back from the sensor equals
  the requested print.
- Aborts the scan on cancellation and on system suspend; after wake-up it
  initializes the sensor again and continues a waiting verification, so the lock
  screen keeps working.
- Supports storage delete and clear, so fprintd removes fingers from the sensor
  too. On a system without stored prints fprintd clears the sensor before the
  first enrollment, which removes every print on it, including prints enrolled
  from Windows on a dual-boot machine.
- Discards stale replies the sensor left behind before an operation starts scanning.

The driver is `elanmoc_legacy`; the upstream `elanmoc` driver is untouched.
The only change to the libfprint core skips sysfs wakeup setup for emulated
USB devices and is used by the tests alone. See
[ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Upgrading from 0.1.x

fprintd stores records per driver name. The Arch package moves existing records
to the new driver name on upgrade and keeps the old files; no new enrollment is
needed. See [INSTALLATION.md](docs/INSTALLATION.md#upgrading-from-01x).

## Build and test

```sh
sha256sum --check checksums.sha256
./tools/test.sh
./tools/test.sh --sanitize
```

These use synthetic USB data only: they install nothing, never open the sensor
and change no authentication settings. Requirements are in
[BUILDING.md](docs/BUILDING.md).

## Arch Linux package

```sh
./tools/export-arch-source.py
cd packaging/arch
makepkg
```

This builds the version in `packaging/arch/PKGBUILD`. Installation and enrollment are
described in [INSTALLATION.md](docs/INSTALLATION.md). The package does not
change PAM, clear the sensor or enroll anything.

## Enrollment and login

Enroll in KDE's user settings or with `fprintd-enroll -f right-index-finger`, and
keep your password. Which login screens accept a fingerprint is decided by PAM,
not by the driver; see [LOGIN.md](docs/LOGIN.md).

## Contributing

Use the issue templates. Do not attach fingerprint records, `FP1-` identity
strings or USB recordings. See [CONTRIBUTING.md](CONTRIBUTING.md) and
[SECURITY.md](SECURITY.md).

## License

Based on [libfprint](https://gitlab.freedesktop.org/libfprint/libfprint) commit
`6f9479c3d55f847c1b3769f28ceb99227f9858cf`; earlier community work is credited
in [NOTICE.md](NOTICE.md). New files are LGPL-2.1-or-later, upstream files keep
their own notices. See [COPYING](COPYING).
