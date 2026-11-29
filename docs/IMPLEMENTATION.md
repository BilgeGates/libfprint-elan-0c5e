# Implementation map

Paths are relative to the bundled `libfprint/` tree. The same changes are in
`patches/`, against the upstream commit named in NOTICE.md.

## Files

| File | Responsibility |
| --- | --- |
| `libfprint/drivers/elanmoc_legacy/elanmoc_legacy.{c,h}` | Device type, initialization, open, close, cancel, suspend and resume |
| `libfprint/drivers/elanmoc_legacy/elanmoc_legacy_usb.c` | USB exchanges, draining, starting and aborting scans |
| `libfprint/drivers/elanmoc_legacy/elanmoc_legacy_match.c` | Verify and identify |
| `libfprint/drivers/elanmoc_legacy/elanmoc_legacy_storage.c` | Enroll, delete and clear storage |
| `libfprint/drivers/elanmoc_legacy/elanmoc_legacy_private.h` | Device structure and functions shared by these files |
| `libfprint/drivers/elanmoc_legacy/elanmoc_legacy_proto.{c,h}` | Command frames, identity frames, `FP1-` identity validation, reply parsers |
| `libfprint/fp-device.c`, `fp-device-private.h` | Deferred close while suspended |
| `libfprint/fpi-device.c` | Skip sysfs wakeup setup for emulated USB devices |
| `libfprint/fprint-list-udev-hwdb.c` | Remove 0c5e from the unsupported-device list |
| `meson.build`, `libfprint/meson.build` | Register the driver |
| `tools/elanmoc-legacy-migrate.c`, `tools/meson.build` | fprintd record migration, installed to `libexecdir/libfprint` |
| `tests/elanmoc_legacy/transcript.c` | Strict USB transcript: scripted steps and the GUsb replacements |
| `tests/elanmoc_legacy/harness.{c,h}` | Test fixtures and helpers |
| `tests/fuzz/fuzz-proto.c`, `tools/fuzz.sh` | libFuzzer target for the protocol parsers |
| `tests/elanmoc_legacy/test-*.c` | Protocol, open, verify, enroll/delete, suspend and migration tests |
| `tests/test-fpi-device.c` | Three core tests for closing a suspended device |

## Driver structure

- `init_run_state()` is the only initialization. Open runs it directly; after
  resume and after clear it runs as a child state machine through
  `legacy_start_init()`. Every state handler records its machine in `task_ssm`, so
  replies always reach the machine that is running.
- `exchange_full()` in `elanmoc_legacy_usb.c` is the only place that submits USB transfers. It selects
  endpoint, timeout and cancellable from the exchange kind and retries a
  zero-length reply up to three times.
- `legacy_exchange_checked()` handles every reply that needs only a parser: on success
  the state machine advances, otherwise it fails with the parser's error.
- `legacy_task_done()` completes every action and then any suspend that was waiting
  for it.
- `legacy_print_set_identity()` builds every print the driver returns, from enrollment
  or from the identity read after a match. `print_get_uid()` reads a stored
  print for deletion and rejects unknown formats. Verification compares the
  complete stored data with `fp_print_equal()`, so a print in another format
  never matches.

The protocol module has no GObject or USB dependencies and is tested on its own.

## Why these decisions exist

- **Separate driver.** The upstream `elanmoc` protocol differs from firmware
  3014 in nearly every command. Branching on the PID inside it made both paths
  harder to review, and touched a driver that other sensors depend on.
- **Matched INFO instead of listing.** Cold INFO returned no data after a fresh
  enrollment, so the slot is read only after the sensor reports a match.
- **Drain before scan.** A scan that is aborted, for example by suspend, may
  leave a reply on endpoint 84 that the next scan would read as its own. This
  was not captured in a USB log; it is a guard against a possible false result,
  and costs one 20 ms read when the endpoint is empty.
- **Initialize again after resume and after clear.** Measured on hardware: in
  both cases the sensor still answered COUNT and MODE, but scans never reported
  a finger. A device that was closed and opened again worked at once, so the
  same initialization is run in the same session. The identification then
  restarts at COUNT rather than resuming a half-finished one.
- **Identity checks before USB.** Delete and enroll validate the identity before
  sending anything, so an invalid or foreign print never reaches the sensor.
- **Two-second reset delay.** A conservative wait after USB reset at open, not
  a measured minimum. It uses a libfprint timeout, not a blocking sleep.
