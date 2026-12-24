# Changelog

## 0.3.0 — 2026-12-24

- Firmware 0302 is supported, with MODE `00`. A user reported the value and tested
  this driver on that firmware (libfprint !724).
- If the initialization after resume or after clearing the storage fails, the
  next verification or enrollment runs it again. Before, it was skipped and
  the scan started on a sensor that was not initialized.
- The firmware version is read before MODE is sent. An unsupported firmware
  used to receive MODE `03` before it was refused. The MODE value now comes from
  a firmware table; for 3014 it is unchanged.
- The driver is two source files, `elanmoc_legacy.c` and `elanmoc_legacy_proto.c`,
  and its `verify` and `probe` functions are gone: libfprint runs verify through
  `identify` and has the same default probe. The commands sent to the sensor are
  unchanged. This is the version proposed upstream.
- Measured on hardware: a suspend while the device is open but idle does not
  stop the sensor from reporting a finger (3 of 3), so nothing is done there.
- Documentation checked against the code: removed a stale sentence about the
  core change, duplicated paragraphs and statements that did not match the code
  (draining happens once per operation, not before every scan; libfprint does
  not call the driver for a delete or clear during suspend).
- The combined release patch is named `elan-0c5e-VERSION.patch`, without the
  firmware version.
- Arch recipe revision 13.

## 0.2.4 — 2026-11-30

- The test of the 2 s wait after the USB reset allows 50 ms of main loop
  latency. libfprint starts timeouts from the iteration time, so under the
  sanitizers the measured wait could be 2 ms short and the test failed at
  random. No driver change.
- Arch recipe revision 12.

## 0.2.3 — 2026-11-30

- A scan the sensor reports as unusable (status `0xfb`) now asks to lift and place
  the finger again instead of a generic retry.
- Remove the libfprint core change to `fp_device_close()`. libfprint documents
  that every operation on a suspended device fails with `BUSY`, including close,
  and the change never fixed an observed failure: the failure after suspend was
  the lost sensor state, fixed by re-initialization in 0.2.0. The bundled
  `fp-device.c` is upstream again.
- The suspend-during-enrollment test now expects `BUSY` for a close while
  suspended and closes after resume.
- Two patches against upstream libfprint instead of three. 80 driver tests.
- Arch recipe revision 11.

## 0.2.2 — 2026-11-29

- Deleting a print the sensor does not hold succeeds. Before, the driver failed
  with "not found", so fprintd refused to enroll a finger again after the
  sensor storage had been cleared (for example by Windows or by a clear in
  another session).
- Report the finger status: "needed" while a scan waits for a finger and
  "present" once the sensor has reported one, so desktops can prompt for it.
- The driver is split into smaller files by responsibility, and the test
  harness into the USB transcript and the fixtures. No behaviour change.
- 79 driver tests in total.
- Arch recipe revision 10.

## 0.2.1 — 2026-11-29

- Accept enrollments without a finger, username or date. libfprint allows a
  client to leave them unset (the identity then reads
  `FP1-00000000-0-00000000-nobody`), but the driver rejected finger 0 and
  failed with the misleading error "Print identity is too long". fprintd
  always sets these fields, so fprintd users were not affected.
- The error for an identity the sensor cannot store now says so.
- Two new tests; 78 driver tests in total.
- `tools/fuzz.sh` fuzzes the protocol parsers with libFuzzer, ASan and UBSan
  and checks their contracts, not only memory safety; 73.8 million inputs in
  ten minutes found no error.
- Arch recipe revision 9.

## 0.2.0 — 2026-11-28

The sensor is now driven by a separate `elanmoc_legacy` driver; the upstream
`elanmoc` driver is unmodified.

- Keep a waiting verification (for example a lock screen) working across system
  suspend: the scan is aborted before sleep, and after resume the sensor is
  initialized again and the scan restarts. Without the new initialization the
  sensor no longer reported a finger after sleep. Enrollment, deletion and
  clearing are refused during suspend and fail cleanly.
- Add storage clear (`40 ff 98`). With delete and clear present libfprint
  reports `FP_DEVICE_FEATURE_STORAGE`, so fprintd now deletes prints from the
  sensor, removes stale sensor prints and clears the sensor before the first
  enrollment. Previously removed fingers stayed on the sensor.
- Discard any reply left on the scan endpoint before each scan, so a result
  from an aborted scan is never taken as the answer to a new one.
- libfprint core: closing a suspended device waits for resume instead of failing
  with "busy". Removed in 0.2.3: the behaviour is documented upstream and the
  change did not fix an observed failure.
- Add `elanmoc-legacy-migrate`, which moves fprintd records from the `elanmoc`
  to the `elanmoc_legacy` driver name. The Arch package runs it on upgrade.
- Replace the earlier tests with 77 driver tests against a strict USB transcript
  that also covers USB reset, claim and release, three new core tests, and a
  sanitizer, static analysis and format check.
- Ship the change as three patches against upstream libfprint.
- Arch recipe revision 8.

## 0.1.2 — 2026-11-27

- Shorter code comments in the driver and tests. No functional change.
- Arch recipe revision 6.

## 0.1.1 — 2026-11-25

- Report a protocol error, instead of passing a NULL error, if the sensor exceeds the enrollment stage count.
- Arch recipe revision 5.

## 0.1.0 — 2026-10-28

First stable project release for ELAN 04f3:0c5e firmware 3014 on the documented HP ProBook 450 G8 / Arch Linux configuration.

- Adapt legacy initialization, enrollment, identification and exact-identity deletion to libfprint 1.94.100.
- Use host references and matched identity reads instead of unreliable cold enumeration.
- Handle cancellation with an explicit sensor abort and validate transfer lengths, identity bounds, acknowledgments and count changes.
- Harden close-error ownership, modern identity parsing, malformed FP1 metadata and the final READY retry boundary.
- Add 26 synthetic public-API scenarios, three parser tests, mutation/stress checks and reproducible sanitizer/leak auditing.
- Provide English documentation, upstream provenance, a standalone patch, deterministic source exports and an Arch source recipe.
