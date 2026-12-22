# Architecture

```text
KDE / fprintd-* clients
          |
        D-Bus
          |
       fprintd                (stores host references per driver name)
          |
  libfprint-2.so.2            (one driver: elanmoc_legacy)
          |
      GUsb / libusb
          |
 ELAN 04f3:0c5e, firmware 3014 (stores templates and matches on chip)
```

This is a libfprint driver in userspace, not a kernel module. The sensor's
matching algorithm, fprintd and the desktop are unchanged.

## Components

| Part | Responsibility |
| --- | --- |
| `drivers/elanmoc_legacy/elanmoc_legacy_proto.c` | Builds command frames and validates replies. No I/O, no state. |
| `drivers/elanmoc_legacy/elanmoc_legacy*.c` | The `FpDevice` subclass, split into device and lifecycle, USB, matching, and storage. |
| `fpi-device.c` (core patch) | Skips sysfs wakeup setup for emulated USB devices, used by the tests. |
| `tools/elanmoc-legacy-migrate.c` | Moves fprintd records from the `elanmoc` to the `elanmoc_legacy` driver name. |

The upstream `elanmoc` driver serves newer ELAN sensors with a different
protocol. Up to 0.1.x this project patched a branch for 0c5e into it; 0.2.0
moves that code into its own driver so that `elanmoc` stays identical to
upstream.

## Identity model

The sensor holds the biometric templates. A libfprint print holds a
Linux-generated `FP1-…` identity, which is also written to the sensor when a
finger is enrolled. A match is accepted only when the sensor reports a match and
the identity it returns for the matched slot equals the requested print.
A slot number alone authenticates nothing.

Slots can be sparse: after deleting slot 0, the remaining finger stayed at
slot 1 with COUNT 1. COUNT is a quantity, not an upper slot bound.

## Features and fprintd

| libfprint feature | Supported | Notes |
| --- | --- | --- |
| Verify, identify | yes | Matching on chip, identity read back after a match |
| Enroll | yes | Nine stages |
| Storage delete | yes | Deletes one print by identity, checks that COUNT falls by one |
| Storage clear | yes | `40 ff 98`, then the sensor is initialized again; COUNT must be 0 |
| Storage list | no | INFO returns no data unless a match came first |
| Capture | no | Match-on-chip sensors do not export images |

Because delete and clear are present, libfprint reports
`FP_DEVICE_FEATURE_STORAGE`. fprintd uses it to delete prints from the sensor
when a user removes a finger, to remove stale sensor prints it finds during the
duplicate check before an enrollment, and to clear the sensor before the first
enrollment on a system with no stored prints. Up to 0.1.x the feature was
missing, so fprintd only deleted its own files and left the templates on the
sensor.

## Initialization

Initialization is one state machine: release the interface if it is claimed,
USB reset, 2 s wait for the firmware, claim interface 0, then READY (retried up
to 500 times), firmware version, MODE, dimensions 79×79 and COUNT. The MODE
value comes from the firmware table; a version that is not in the table is
refused before MODE is sent (see [Protocol](PROTOCOL.md#firmware-versions)).

It runs at open, and as a child step of an action after an event that resets
the firmware's scan state. On this firmware two such events were found on
hardware: system suspend and clearing the storage. Afterwards the sensor still
answers commands, but a scan never reports a finger until it is initialized
again. There is no firmware command to announce a power transition, so the
driver restores a known state the same way an open does.

## State machines

While a scan waits for a finger the driver reports the finger status
"needed", and "present" once the sensor has answered.

All USB traffic goes through one exchange helper, which sends a frame and reads
a reply from the command endpoint (5 s timeout), the scan endpoint (no timeout,
cancellable) or the scan endpoint with a 20 ms drain timeout.

- **Open**: initialization.
- **Verify / identify**: initialization (only after a resume during the scan), COUNT (no prints
  → no match), MODE, drain stale scan replies, IDENTIFY scan, INFO for the
  matched slot, identity comparison.
- **Enroll**: COUNT (10 prints → storage full), drain, nine accepted scan stages, COMMIT of the identity.
- **Delete**: identity check before any traffic, COUNT, DELETE, COUNT again; the count must fall by exactly one. A
  print the sensor does not hold (empty sensor, or DELETE answers `40 fe`)
  counts as deleted: the print is already gone, and fprintd refuses to enroll
  a finger again while deleting its old print fails.
- **Clear**: CLEAR, initialization, then the COUNT read by it must be 0.
- **Close**: ABORT, release the interface.

## Cancellation

Cancelling an operation cancels the pending scan read. The driver then sends
ABORT, which has no reply, and completes the operation as cancelled. If ABORT
fails, the failure is logged and the operation still completes as cancelled.

## Suspend and resume

libfprint calls the driver's `suspend` before the system sleeps only while an
enrollment, verification or identification runs; it waits for a delete or clear
to finish, and completes suspend itself for an idle device.

- **Idle device**: the driver is not called and does nothing. On hardware the
  sensor still reported the finger after such a suspend (3 of 3).
- **Verify or identify waiting for a finger**: the scan is cancelled and ABORT
  is sent; then suspend completes. If suspend arrives between two steps, the
  driver stops before the next scan. On resume the sensor is initialized again
  and the operation restarts at COUNT, so the waiting client, such as a lock
  screen, gets a result without starting over. A cancellation that arrives while
  suspended completes the operation as cancelled on resume. If the system
  suspends again during initialization, the driver stops before the scan again.
- **Enroll**: suspend returns `NOT_SUPPORTED`. libfprint then fails the
  enrollment with `BUSY`, and the device stays usable after resume.

### Close while suspended

libfprint rejects every operation on a suspended device with `BUSY`, including
`fp_device_close()`; this is documented for `fp_device_suspend()`. The driver
does not change that. A close after resume sends ABORT and releases the
interface as usual.

## Stale replies

A scan that is aborted, for example by suspend, may leave a result on the scan
endpoint, and the next scan would read that old result as its own. This was not
captured in a USB log; draining is a guard against it. Before a verification,
identification or enrollment starts scanning, the driver reads the scan
endpoint with a 20 ms timeout until it is empty, at most 16 times. Each discarded reply is logged as a warning, and if the endpoint is
still not empty after 16 reads the operation fails instead of trusting it.
