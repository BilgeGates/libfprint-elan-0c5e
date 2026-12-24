# 0.3.0

Released 2026-12-24. Sensors with firmware 0302 are supported; a user tested the
driver on one (libfprint !724). The firmware version is now read before the MODE
command is sent, so an unknown firmware is refused without receiving it. If the
initialization after resume or after clearing the storage fails, the next
verification or enrollment repeats it. The driver code is the version proposed
upstream in !724. Enrolled fingers stay valid. Arch recipe revision
1:1.94.100-13.

# 0.2.4

Released 2026-11-30. Test-only release: the check of the wait after the USB
reset no longer fails at random under the sanitizers. The driver is unchanged
from 0.2.3. Arch recipe revision 1:1.94.100-12.

# 0.2.3

Released 2026-11-30. The bundled libfprint core is upstream code again: the
change that let a suspended device be closed is removed. libfprint documents
that a suspended device rejects every operation, including close, with `BUSY`,
and the change never fixed an observed failure; the failure after suspend was
the lost sensor state, fixed in 0.2.0. A scan the sensor reports as unusable
now asks to lift and place the finger again. Arch recipe revision
1:1.94.100-11.

# 0.2.2

Released 2026-11-29. Enrolling a finger again now works after the sensor
storage was cleared elsewhere: deleting a print the sensor no longer holds
succeeds. The driver also reports when a finger is needed and when one is on
the sensor. Arch recipe revision 1:1.94.100-10.

# 0.2.1

Released 2026-11-29. Enrollment now works for libfprint clients that do not
set a finger, username or date, such as the upstream umockdev test script.
fprintd always sets them and was not affected. Arch recipe revision
1:1.94.100-9.

# 0.2.0

Released 2026-11-28. The sensor moves from a patched `elanmoc` driver to its own
`elanmoc_legacy` driver, and the release fixes fingerprint authentication after
system suspend.

Before this release a lock screen that was waiting for a finger could stop
responding after sleep until the sensor was power-cycled. The driver had no
suspend support, libfprint refused to close a suspended device, and the sensor
stops reporting a finger after sleep until it is initialized again. All three
are fixed. (0.2.3 note: the close behaviour is documented upstream and was not
shown to cause the failure; the core change is removed in 0.2.3.) The driver also discards any reply an aborted scan may have left
before starting the next one; see [ARCHITECTURE.md](ARCHITECTURE.md).

The driver now supports clearing the sensor storage. fprintd therefore deletes
prints from the sensor when a finger is removed; up to 0.1.x those templates
stayed on the sensor. On a system with no stored prints, fprintd clears the
sensor before the first enrollment, which also removes such leftovers.

Upgrading changes the driver name under which fprintd stores records. The Arch
package migrates existing records automatically and keeps the old files, so no
new enrollment is needed. Other installations run `elanmoc-legacy-migrate`
once; see [INSTALLATION.md](INSTALLATION.md).

Offline validation covers 77 driver tests, three new core tests, sanitizers,
static analysis and mutation testing. Suspend, migration, delete, clear and
enrollment were also tested on the hardware; see [TESTING.md](TESTING.md). Arch recipe
revision 1:1.94.100-8.

# 0.1.2

Released 2026-11-27. Code comments in the driver and its tests were shortened. There is no functional change; the offline test suite passes. Arch recipe revision 1:1.94.100-6.

# 0.1.1

Released 2026-11-25. Maintenance release of 0.1.0 for ELAN 04f3:0c5e firmware 3014.

- If the sensor reports more enrollment stages than expected, the driver now fails with a protocol error. Previously it passed a NULL error to the state machine. This path is not reached in normal operation.
- Arch recipe revision 1:1.94.100-5.

No wire protocol or identity handling changed. The offline test suite passes with this change. Normal enrollment on the physical sensor does not reach this path.

# 0.1.0 — first stable release

Released 2026-10-28 for the documented ELAN 04f3:0c5e firmware 3014 target, tested on HP ProBook 450 G8 / Arch Linux x86_64.

This community libfprint adaptation supports legacy initialization, nine-stage enrollment, sensor matching with exact Linux identity comparison, cancellation and identity-specific deletion. The original hardware lifecycle covered positive and negative verification, deletion while retaining another record, reenrollment and reopening. KDE integration and fingerprint screen unlock after reboot/password login were reported working. The hardware tester subsequently confirmed the updated driver works before authorizing this stable release.

Parser bounds/metadata checks, close-error ownership and READY boundary handling were hardened during the local audit. Offline validation includes 26 API scenarios, three parser tests including 300,608 mutations, 100 extra enroll/delete cycles, 1,000 verification operations, ASan/UBSan/LSan controls and Clang analysis. See [SECURITY-AUDIT.md](SECURITY-AUDIT.md).

The release includes full source, the pinned-base patch, a generated Arch source snapshot, English documentation and report templates. Arch recipe version: 1:1.94.100-4; project version: 0.1.0. No private prints, vendor binaries, decompiled routines or prebuilt package are distributed.

The conservative two-second reset recovery delay remains. Suspend/resume, other hardware/firmware and non-Arch runtime are unverified. This is a community stable release for the tested target, not an official HP/upstream release or independent security certification.
