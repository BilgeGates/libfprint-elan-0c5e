# Local source security audit — 2026-11-28 (0.2.0)

> **Correction, 2026-11-30.** The row "Close refused while suspended" below
> describes documented libfprint behaviour, not a defect: `fp_device_suspend()`
> states that every operation on a suspended device, including close, fails
> with `BUSY`. That this kept fprintd holding the device was inferred from the
> code and never observed. 0.2.3 removes the core change.

Scope: the `elanmoc_legacy` driver and protocol module, the two core patches,
the migration tool and the test harness. The audit was done by the project on
synthetic USB data only. It is not an independent assessment or certification,
and does not claim that no vulnerability remains. The earlier 0.1.0 audit
covered the previous `elanmoc` adaptation, which this release replaces.

## Trust model

- Matching happens in the sensor firmware. The driver accepts a match only if
  the identity read back for the matched slot equals the requested print.
- Every USB reply is untrusted: reads have a fixed maximum length, and length,
  header, status and identity fields are checked before use.
- Stored prints are untrusted too. Delete checks the data format, reserved
  bytes and `FP1-` identity before any USB traffic. Verification compares the
  complete stored data with the identity read from the sensor.
- Out of scope: a compromised root account, a malicious replacement sensor or
  firmware, spoofing and liveness, PAM policy. The legacy protocol has no
  sensor attestation, and the `FP1-` identity is not a secret.

## Findings since 0.1.2

| Finding | Effect | Change |
| --- | --- | --- |
| Possible stale scan replies | A result left on endpoint 84 by an aborted scan would be read as the result of the next scan. Not captured in a USB log | Drain endpoint 84 before every scan; fail if it does not empty |
| No suspend support | Suspend during a scan failed; with the core issue below fprintd could keep the device claimed | Abort and park the scan on suspend, restart on resume |
| Close refused while suspended (core) | `fp_device_close()` returned `BUSY` during suspend and fprintd could not release the device | Defer the close until resume |
| Sensor state lost after suspend and after clear | Scans never reported a finger; a waiting lock screen could not be unlocked by fingerprint | Initialize the sensor again (reset, wait, handshake) |
| Removed fingers stayed on the sensor | Without storage clear, libfprint did not report the storage feature, so fprintd never deleted sensor prints | Add clear storage; fprintd now deletes on the sensor |

The failure after suspend was seen on hardware with 0.1.2; see
[TESTING.md](TESTING.md). The missing suspend support and the core issue were
then found in the code, the lost sensor state and the missing storage feature
during the 0.2.0 hardware tests.
Mutation testing also showed that no test covered the reserved-byte check on
delete; the check was correct, and a test now covers it.

## Validation

- Whole build with ASan and UBSan; all suites pass with LeakSanitizer enabled.
  A deliberate 37-byte leak is detected first. No suppressions are used.
- `gcc -fanalyzer` and the Clang static analyzer on the driver, protocol module
  and `fp-device.c` with the project's compile flags: no diagnostics.
- Every byte of 64- and 71-byte INFO replies is set to every value, every
  status value 0–255 is parsed, and every reply length is tried.
- Mutation testing of driver, protocol and core; see [TESTING.md](TESTING.md).
- libFuzzer (`tools/fuzz.sh`) on every reply parser and the identity check,
  with ASan and UBSan and inputs copied to exact-size buffers. Besides memory
  errors it aborts when a parser breaks its contract: an error exactly when it
  fails, COUNT at most 10, a matched slot below 10, a returned identity inside
  the reply and valid, and every valid identity reading back unchanged from the
  INFO frame it is committed as. 73.8 million inputs in ten minutes: no error.
- An automated security review of the driver, the migration tool, the Arch
  scriptlet and the `fp-device.c` change (2026-11-28, low effort, one
  researcher and a verification panel) reported no finding.
- Identity frames are bounded at compile time: the longest accepted identity
  (57 bytes) fits the shortest accepted INFO reply.

## Migration tool

`elanmoc-legacy-migrate` runs as root from the package scriptlet. It reads only
`<storage>/<user>/elanmoc/<device>/<finger>`, accepts only on-sensor prints with
an `FP1-` identity and zero reserved bytes, never deletes or overwrites a file,
and writes new files atomically with mode 0600. Files are parsed with
libfprint's `fp_print_deserialize()`.

## Two-second reset delay

`ELAN_LEGACY_RESET_DELAY_MS` is a conservative wait after every USB reset. It is not a security rule and not a measured minimum. It runs as a
libfprint timeout, not a blocking sleep.

## Remaining limits

Hardware results for 0.2.0 are recorded separately. If an enrollment is
cancelled while the final commit is in flight (a few milliseconds), the sensor
may keep the print while fprintd reports the enrollment as cancelled; the record
is then unused. Sanitizers see only the
paths the tests execute. Other hardware, firmware and distributions, malicious
firmware, false-accept rates and liveness are not covered.

## Changes after this audit

- 0.2.3 removed the core change to `fp_device_close()`; see the correction at
  the top.

## Reproduce

```sh
./tools/test.sh --sanitize
```

It needs no root and no sensor, and stops if the leak detector does not work.
