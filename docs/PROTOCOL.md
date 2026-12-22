# Firmware 3014 protocol notes

Target: USB `04f3:0c5e`, interface 0, firmware raw bytes `30 14`, sensor dimensions `4f 00 4f 00` (79×79).

## Endpoints and commands

| Operation | OUT bytes / size | IN endpoint / result |
| --- | --- | --- |
| READY | `40 ff 00`, 3 bytes | 83, `40 03` |
| Firmware | `40 19`, 2 bytes | 83, raw version, for example `30 14` (no 40 prefix) |
| Mode | `40 ff 14 mode`, 4 bytes; the value depends on the firmware | 83, `40 00` |
| Dimensions | `00 0c`, 2 bytes | 83, four dimension bytes |
| Active count | `40 ff 04`, 3 bytes | 83, `40 NN` |
| Identify | `40 ff 03`, 3 bytes | 84, `40 slot` or a status code (see below) |
| Enroll stage | `40 ff 01 count 09 stage 00`, 7 bytes | 84, `40 00` accepted, other values retry |
| Matched identity | `40 ff 12 slot`, 4 bytes | 83, request 71 bytes; accepted identity frame sizes 64 or 71 |
| Commit | `40 ff 11` + 69-byte identity body | 83, two-byte ACK |
| Delete | `40 ff 13` + the same identity body | 83, two-byte ACK, then separate COUNT verification |
| Abort | `40 ff 02`, 3 bytes | No IN request |
| Clear storage | `40 ff 98`, 3 bytes | 83, `40 00` after about 0.5 s; COUNT is 0 afterwards |

All endpoints above are hexadecimal. Ordinary replies are bounded and validated. Capture reads are cancellable; the abort write is not tied to the already-cancelled read token.

In the enroll frame, `count` is the current number of stored prints. The
firmware chooses the slot itself.

## Scan status codes

| Second byte | Meaning |
| --- | --- |
| `00`–`09` | Match at this slot |
| `fd` | No match |
| `41`–`44` | Finger off-center; retry |
| `fb` | Unusable image; lift and place the finger again |
| other | Retry |

Delete answers `40 fe` when the identity is not stored and `40 00` on success.

## Firmware versions

MODE is sent during initialization and before every identification. Its value
depends on the firmware, so the version is read first, and a version that is
not listed here is refused without sending MODE.

| Firmware | Mode | Verified |
| --- | --- | --- |
| `0302` | `00` | By a user on another HP ProBook 450 G8 with a patched `elanmoc` (libfprint !724); not yet with this driver |
| `3014` | `03` | On hardware by this project, see [Testing](TESTING.md) |

On `0302`, the same user reported that mode `03` answers every scan with
`40 fd` (no match). Once mode `00` was set, matching kept working across USB
resets until the storage was cleared, so a test should start with a clear.

A wrong value can do harm: for the related sensor `04f3:0c55`, a user reported
that mode `03` erased the stored prints (libfprint !668).

### Adding a firmware

1. Read the version from the error `Firmware XXXX is not supported`.
2. Find the MODE value on a sensor whose prints may be lost. COUNT
   (`40 ff 04`) must be the same before and after MODE.
3. Check on that sensor: enroll, verify, a wrong finger, identify, delete,
   clear, and a verification waiting across suspend.
4. Add the version to `firmwares[]` in `elanmoc_legacy_proto.c`, extend
   `test_firmware_lookup` and add a row to the table above.

A firmware that differs in more than the MODE value gets a new field in
`ElanLegacyFirmware`, not a version check in the driver code.

## Firmware state

After system suspend, and after clear storage, the firmware still answers
commands but scans no longer report a finger. A USB reset, the 2 s wait and the
READY…COUNT handshake restore it; no firmware command for power transitions is
known. This was seen when the suspend interrupted a scan; after a suspend with
the device open but idle the scan still worked. The clear opcode is the one used across the ELAN match-on-chip family
(upstream `elanmoc_remove_all_cmd`); on firmware 3014 it was confirmed on the
tested sensor.

## Stale scan replies

An aborted scan may leave a reply on endpoint 84; this was not captured in a
USB log. Before a
verification, identification or enrollment starts scanning, the driver reads
endpoint 84 with a 20 ms timeout until it times out or
returns no data, at most 16 times.

## Linux identity representation

The Linux-generated `FP1-…` string carries date, finger, random identifier and username metadata. It is not a biometric template or a secret password.

The current implementation's 69-byte identity body is:

```text
body[0..3] = 00 00 00 00
body[4]    = UID byte length
body[5..]  = UID bytes
remainder  = zero padding
```

The maximum accepted UID is 57 bytes, fitting the shortest accepted 64-byte INFO reply (2-byte reply header + 5-byte body header + 57 UID bytes). Longer generated identities fail before a persistent commit. This layout is this Linux implementation's representation; it is not a generic parser for Windows SID records.

## Evidence and limits

- HP SP152998 analysis: matched SID read requests 71 bytes; full-identity non-dual-OS commit/delete uses a 72-byte frame with a supplied 69-byte body.
- Local hardware: matching with the earlier 128-byte zero-padded commit reference, new 72-byte commits, identity deletion, reenrollment, negative matching, cancellation recovery and both identities after reopening passed.
- COUNT was observed as 0, 1 and 2 in the clean/re-enrollment lifecycle. Indices remained sparse after deletion.
- An explicit historical HP clear received ACK `40 00` and a fresh COUNT 0, while INFO retained old metadata. Therefore metadata non-emptiness does not prove an active enrollment or failure of logical deletion.

Clear storage is only sent when a client asks for it; fprintd does so before the first enrollment on a system with no stored prints. It is never used as a fallback for a failed delete or enrollment. No claim is made about physical secure erasure of flash. No proprietary decompiled functions are included here.
