# Patches

Apply in order with `git apply` at the root of a clean libfprint tree at commit
`6f9479c3d55f847c1b3769f28ceb99227f9858cf`. Together they reproduce the bundled
`libfprint/` tree exactly.

| Patch | Change |
| --- | --- |
| `0001-fpi-device-skip-wakeup-setup-for-emulated-usb-devices.patch` | Core: emulated GUsb devices have no sysfs, so skip wakeup setup for them. Needed by the transcript tests only. |
| `0002-elanmoc_legacy-add-driver-for-elan-04f3-0c5e.patch` | The driver, its tests, the migration tool, and removal of 0c5e from the unsupported list. |

The driver, with a umockdev test recorded on the sensor instead of these unit
tests and without the migration tool, is proposed upstream as a merge request.
