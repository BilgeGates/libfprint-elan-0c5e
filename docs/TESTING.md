# Verification record

## Automated checks

`./tools/test.sh` builds the library with only `elanmoc_legacy` and runs every
unit test. `./tools/test.sh --sanitize` runs the same tests with ASan, UBSan and
LeakSanitizer. No physical USB device is used: `libusb_init` is replaced with a
hard failure in the driver tests.

| Suite | Tests | Covers |
| --- | --- | --- |
| `elanmoc-legacy-proto` | 11 | Every frame, the firmware table, identity bounds and format, all 256 status values, every byte of INFO replies mutated to every value, every reply length |
| `elanmoc-legacy-open` | 17 | READY retry and exhaustion, unknown firmware refused before MODE, wrong dimensions, refused MODE, invalid COUNT, short replies, transport errors, empty packets, failed USB reset and claim, failed ABORT and failed release on close |
| `elanmoc-legacy-verify` | 42 | Match, finger status while waiting and after the scan, short INFO, no match, other or foreign identity, empty identity, empty sensor, retries (center, lift and place again, general), stale replies and a stale flood, transport errors, cancellation (including a failed ABORT and cancel before scan), identify with and without the print in the gallery |
| `elanmoc-legacy-enroll-delete` | 18 | Enrollment, enrollment without finger, username or date, full storage, refused commit, cancel, identity too long; delete success, print already absent and empty sensor (both succeed), unchanged count, foreign print, unknown print format; clear success, refused, prints remaining, transport error, failed initialization after clear and its retry by the next action |
| `elanmoc-legacy-suspend` | 24 | Idle, during scan, between steps, failed ABORT, cancel while suspended, suspend after match, device lost on resume, failed initialization after resume and its retry by the next verification, cancel and a second suspend during that initialization, no reset for the next verification, suspend during enrollment |
| `elanmoc-legacy-migrate` | 5 | Record migration, re-run, foreign record, dry run, conflicting target |
| `fpi-device`, `fpi-ssm`, `fpi-assembling` | upstream | Unchanged upstream suites |

The verify and suspend suites and two open tests run once for firmware 3014
and once for 0302.

### How the driver tests work

The tests run the real driver through the public libfprint API on an emulated
GUsb device. The harness replaces `g_usb_device_bulk_transfer_async` and checks
every transfer against a scripted transcript: direction, endpoint, exact bytes,
timeout and whether it is cancellable. USB reset, interface claim and release
are scripted steps too, and the wait between reset and claim must be at least
2 s minus 50 ms of main loop latency. An unexpected transfer, a
missing one or a leftover step fails the test. All tests run with
`G_DEBUG=fatal-warnings`; a warning the test does not explicitly expect fails
it.

80 driver test cases in total.

### Evidence that the tests catch errors

- **Mutation testing**: deliberate faults were inserted one at a time and the
  suites rerun. Driver, first round: 11 of 11 caught (suspend not stopping the
  scan, no park before the next scan, stale reply accepted, identity comparison
  removed, no restart on resume, suspend never completed, ABORT not parking, an
  extra empty packet allowed, delete count check removed, an extra enroll stage,
  print format not checked). Initialization and clear: 16 of 16 caught (no
  initialization on resume or after clear, no USB reset, no reset wait, init
  step always skipped, init flag never cleared, cancel or error during
  initialization ignored, interface not released, claimed state not tracked,
  open failure keeping the interface, clear refusal or remaining prints
  ignored). Three mutants first survived — print format, reset wait and the
  init flag — and each led to a new test. Protocol: 6 of 7 caught; the remaining
  mutant was equivalent and its check became a compile-time assertion.
- **Sanitizers**: whole build with `-Db_sanitize=address,undefined`, all suites
  pass with leak detection on and no reports. A deliberate 37-byte leak is
  detected first, so a clean run means the detector works.
- **Static analysis**: `gcc -fanalyzer` and the Clang static analyzer on every
  driver source file with the project's compile flags: no diagnostics.
- **Format**: all new and changed files pass libfprint's
  `scripts/uncrustify.cfg` (uncrustify 0.83).
- **Package**: for 0.2.0, `makepkg` build, `check()` (9 of 9 suites) and
  package for recipe revision 8; that package was used for the 0.2.0 hardware
  tests below.

These checks cover what the tests execute. They do not prove that the driver is
free of all defects.

## Hardware results

### 0.3.0, firmware check before MODE (2026-12-22)

The driver code of 0.3.0, through the libfprint API on firmware 3014:

| Test | Result |
| --- | --- |
| Verification | matched |
| Verification for 10 s without a finger | no result |
| Verification waiting across suspend | matched after resume |

### 0.3.0, before the firmware change (2026-12-21)

The driver with only `identify`, through the libfprint API on the same laptop:

| Test | Result |
| --- | --- |
| Verification | 3 of 3 matched |
| Identification | 2 of 2 matched |
| Verification with a finger that is not enrolled | Rejected |
| Verification waiting across suspend | Matched after resume, with the full 2 s wait after the reset |

Three more suspend rounds do not count: in one the test script blocked the main
loop, which cut the wait short (it matched), and in two the finger was read before
the laptop slept.

### Firmware 0302 (user report, 2026-12-23)

Reported by a user in libfprint !724, not measured by this project: HP ProBook
450 G8, firmware 0302, Ubuntu 26.04, fprintd 1.94.5, with the driver as proposed
upstream (commit `d647a6bf`). The storage was cleared and the finger enrolled
again first.

| Check | Result |
| --- | --- |
| Enroll, then verify | match |
| Finger that is not enrolled | rejected |
| Delete | works, `fprintd-list` is empty afterwards |
| Verify after s2idle, sensor idle during sleep | match |
| Verify waiting across s2idle | match, 2 of 2 |

### 0.2.0 (2026-11-28)

HP ProBook 450 G8, Arch Linux, kernel 7.3.4, fprintd 1.94.5, sleep mode s2idle.

| Test | Result |
| --- | --- |
| Upgrade from revision 7: record migration, then verification without new enrollment | Passed |
| Suspend with no client using the sensor (fprintd had closed it), then verification | Passed |
| Verification waiting across suspend (lock screen case), first build without re-initialization | Failed 3 of 3: the sensor answered COUNT and MODE but never reported the finger |
| Same, with re-initialization on resume | Passed 6 of 6 in two runs of three rounds |
| Normal verification after each resume | 5 of 6 matched; the one rejection was followed by matches of the same finger |
| fprintd delete: print removed from the sensor | Passed, COUNT fell by one |
| fprintd first enrollment: clear storage | Passed: acknowledged after about 0.5 s, COUNT 0 |
| Enrollment in the same session after clear, without re-initialization | Failed: no finger reported |
| Enrollment after clear with re-initialization, through the libfprint API and through fprintd | Passed, nine stages and commit |
| Verification after the new enrollment | 3 of 3 matched after one rejected touch |

One fprintd enrollment after clear with re-initialization did not react to the
finger. It followed several interrupted test operations, and it did not repeat
in the four later enrollments after clear (three through the libfprint API, one
through fprintd). It is recorded here because the cause was not identified.

The machine's own sleep problems — an SD card reader event that aborts the
first suspend attempt, no S0ix residency, and an embedded-controller CPU limit
after long sleeps — were checked against the timestamps and did not coincide
with the failures above.

### Matching under different conditions (0.2.2, 2026-11-29)

Ten verifications per case against one enrolled right index finger,
through fprintd. Matching is done by the sensor firmware; the driver only
reports its result.

| Case | Matched |
| --- | --- |
| Normal touch | 10/10 |
| Dry, cold finger | 10/10 |
| Rotated about 45° | 1/10 |
| Fingertip only | 0/10 |
| Wet finger | 1/10 |
| Other finger of the same user (left index) | 0/10 |
| Other finger of the same user (right thumb) | 0/10 |
| Another person | 0/9, one attempt timed out |

After a new enrollment that varied the placement over the nine stages:
normal 10/10, rotated 8/10, fingertip 10/10, wet 4/10, dry 9/10, other
fingers and another person 0/30.

Suspend with a waiting verification, 0.2.2: 3/3, and 3/3 control
verifications after resume.

No other finger or person was accepted: 0 of 29 attempts with the first
enrollment, 0 of 30 with the second. That is too few to estimate a false-accept
rate. Rotated, partial and wet touches are mostly rejected by
the 79×79 sensor; varying the placement during the nine enrollment stages
should help.

### Single touches (0.2.2 package, 2026-11-29)

Ten `fprintd-verify` runs, one touch each with the enrolled finger, sensor not
cleaned beforehand: 6 matched and 4 ended with status `fd` (no match). In two
runs the sensor first returned `fb` (unusable image) five and six times before
its final answer. Every touch was detected; none timed out.

### Open device across suspend, quick reopen (2026-12-21)

Driver without any action for an idle suspend, one touch per scan. The question
is whether the sensor reports the finger at all.

| Test | Finger reported |
| --- | --- |
| Suspend with the device open and idle, then verification | 3 of 3 |
| Device reopened at once after closing | 5 of 5 |
| Device reopened after 3 s | 5 of 5 (one no-match) |

### Fault seen with 0.1.2 (2026-11-28)

After suspend with the lock screen waiting for a finger, authentication did not
respond for about a minute; in another run it did not recover until the laptop
was powered off. After a power cycle, three of three verifications matched.
No USB log of the failure was captured. The code review that followed found the
missing suspend support; the 0.2.0 hardware tests above then showed that the
sensor also needs to be initialized again after resume. A libfprint core change
to closing a suspended device was shipped from 0.2.0 to 0.2.2 but never shown
to matter; libfprint documents that behaviour, and 0.2.3 removed the change.

### 0.1.x lifecycle

HP ProBook 450 G8, 04f3:0c5e, firmware 3014, 79×79, Arch x86_64, with the
earlier `elanmoc` adaptation:

1. Existing right-index sensor match and exact host UID match.
2. Unregistered left-little finger → no match.
3. No-finger verification cancelled after three seconds.
4. Right-index match immediately after cancellation.
5. Nine-stage right-middle enrollment and match.
6. Exact deletion of right-index; COUNT 2 → 1.
7. Retained middle finger still matches at slot 1.
8. Deleted right-index finger → no match.
9. Right-index re-enrollment; match at slot 0.
10. Three close/open cycles.
11. Both identities match after reopening; final COUNT 2.

The user also reported KDE enrollment and deletion and fingerprint screen
unlock after a reboot and password login. See [LOGIN.md](LOGIN.md).

## Not established

Other laptops and firmware, distributions other than Arch, clean-chroot package
builds and an independent security review. The umockdev replay test recorded
on the sensor belongs to the upstream merge request and is not part of this
repository's test runs.

The packaged library contains the build directory path of upstream libfprint's
test emulation helper (`FPI_EMULATION_HELPER_BUILDDIR`), which makepkg reports
as a `$srcdir` reference. This comes from upstream and is not changed here.
