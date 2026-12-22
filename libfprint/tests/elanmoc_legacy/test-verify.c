/*
 * ELAN 04f3:0c5e driver tests: verification and identification
 * Copyright (C) 2026 Khatai Huseynzada
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include "harness.h"
#include "drivers/elanmoc_legacy/elanmoc_legacy.h"
#include "drivers/elanmoc_legacy/elanmoc_legacy_proto.h"

#define DRIVER_DOMAIN "libfprint-elanmoc_legacy"

static gboolean
verify (Fixture *fixture, const char *uid, gboolean *matched, GError **error)
{
  g_autoptr(FpPrint) print = make_print (fixture->device, uid);

  return fp_device_verify_sync (fixture->device, print, NULL, NULL, NULL, matched, NULL, error);
}

static void
assert_verify (Fixture *fixture, gboolean expect_match)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = !expect_match;

  g_assert_true (verify (fixture, TEST_UID, &matched, &error));
  g_assert_no_error (error);
  g_assert_cmpint (matched, ==, expect_match);
}

static void
assert_verify_error (Fixture *fixture, GQuark domain, gint code)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = TRUE;

  g_assert_false (verify (fixture, TEST_UID, &matched, &error));
  g_assert_error (error, domain, code);
  g_assert_false (matched);
}

static void
test_match (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info (TEST_UID, ELAN_LEGACY_REPLY_MAX);

  assert_verify (fixture, TRUE);
}

static void
release_when_finger_needed (gpointer data)
{
  FpDevice *device = data;

  g_assert_cmpint (fp_device_get_finger_status (device), ==, FP_FINGER_STATUS_NEEDED);
  scan_release ("40 00");
}

static void
assert_finger_present (gpointer data)
{
  g_assert_cmpint (fp_device_get_finger_status (FP_DEVICE (data)), ==, FP_FINGER_STATUS_PRESENT);
}

static void
test_finger_status (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan_hold ();
  after_last_step (release_when_finger_needed, fixture->device);
  expect_out ("40 ff 12 00");
  after_last_step (assert_finger_present, fixture->device);
  expect_reply_info (TEST_UID, ELAN_LEGACY_REPLY_MAX);

  g_assert_cmpint (fp_device_get_finger_status (fixture->device), ==, FP_FINGER_STATUS_NONE);
  assert_verify (fixture, TRUE);
  g_assert_cmpint (fp_device_get_finger_status (fixture->device), ==, FP_FINGER_STATUS_NONE);
}

static void
test_match_short_info (Fixture *fixture, gconstpointer data)
{
  script_identify (2);
  expect_scan ("40 07");
  expect_out ("40 ff 12 07");
  expect_reply_info (TEST_UID, ELAN_LEGACY_INFO_SHORT);

  assert_verify (fixture, TRUE);
}

static void
test_no_match (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 fd");

  assert_verify (fixture, FALSE);
}

static void
test_other_identity (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info (OTHER_UID, ELAN_LEGACY_REPLY_MAX);

  assert_verify (fixture, FALSE);
}

static void
test_foreign_record (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info ("WIN-S-1-5-21-0000000000-000", ELAN_LEGACY_REPLY_MAX);

  assert_verify (fixture, FALSE);
}

static void
test_empty_identity (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info ("", ELAN_LEGACY_REPLY_MAX);

  assert_verify_error (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_empty_sensor (Fixture *fixture, gconstpointer data)
{
  expect_out ("40 ff 04");
  expect_reply ("40 00");

  assert_verify (fixture, FALSE);
}

static void
test_retry_center (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 42");

  assert_verify_error (fixture, FP_DEVICE_RETRY, FP_DEVICE_RETRY_CENTER_FINGER);
}

static void
test_retry_remove (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 fb");

  assert_verify_error (fixture, FP_DEVICE_RETRY, FP_DEVICE_RETRY_REMOVE_FINGER);
}

static void
test_retry_general (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 fe");

  assert_verify_error (fixture, FP_DEVICE_RETRY, FP_DEVICE_RETRY_GENERAL);
}

/* A reply left over from an interrupted session must never decide a scan. */
static void
test_stale_replies (Fixture *fixture, gconstpointer data)
{
  expect_out ("40 ff 04");
  expect_reply ("40 01");
  expect_mode ();
  expect_drain_stale ("40 00");
  expect_drain_stale ("40 00");
  expect_drain_empty ();
  expect_out ("40 ff 03");
  expect_scan ("40 fd");

  g_test_expect_message (DRIVER_DOMAIN, G_LOG_LEVEL_WARNING, "*stale 2-byte scan reply*");
  g_test_expect_message (DRIVER_DOMAIN, G_LOG_LEVEL_WARNING, "*stale 2-byte scan reply*");
  assert_verify (fixture, FALSE);
  g_test_assert_expected_messages ();
}

static void
test_stale_flood (Fixture *fixture, gconstpointer data)
{
  expect_out ("40 ff 04");
  expect_reply ("40 01");
  expect_mode ();
  for (guint i = 0; i < ELAN_LEGACY_DRAIN_MAX; i++)
    {
      expect_drain_stale ("40 00");
      g_test_expect_message (DRIVER_DOMAIN, G_LOG_LEVEL_WARNING, "*stale 2-byte scan reply*");
    }

  assert_verify_error (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_test_assert_expected_messages ();
}

static void
test_scan_empty_packets (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  for (guint i = 0; i < ELAN_LEGACY_EMPTY_READS_MAX; i++)
    expect_scan ("");
  expect_scan ("40 fd");

  assert_verify (fixture, FALSE);
}

static void
test_scan_transport_error (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan_error (G_USB_DEVICE_ERROR_NO_DEVICE);

  assert_verify_error (fixture, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NO_DEVICE);
}

static void
test_info_transport_error (Fixture *fixture, gconstpointer data)
{
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_error (G_USB_DEVICE_ERROR_TIMED_OUT);

  assert_verify_error (fixture, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_TIMED_OUT);
}

static void
cancel_now (gpointer cancellable)
{
  g_cancellable_cancel (cancellable);
}

static void
cancel_when_held (gpointer cancellable)
{
  g_assert_true (scan_is_held ());
  g_cancellable_cancel (cancellable);
}

/* abort_error: 0 when the abort command succeeds. */
static void
run_cancelled_verify (Fixture *fixture, gint abort_error, GError **error)
{
  g_autoptr(FpPrint) print = make_print (fixture->device, TEST_UID);
  g_autoptr(GCancellable) cancellable = g_cancellable_new ();
  g_autoptr(GAsyncResult) result = NULL;
  gboolean matched = TRUE;

  script_identify (1);
  expect_scan_hold ();
  after_last_step (cancel_when_held, cancellable);
  if (abort_error)
    expect_out_error ("40 ff 02", abort_error);
  else
    expect_out ("40 ff 02");

  fp_device_verify (fixture->device, print, cancellable, NULL, NULL, NULL,
                    store_result, &result);
  g_assert_false (fp_device_verify_finish (fixture->device, wait_result (&result),
                                           &matched, NULL, error));
  g_assert_false (matched);
}

static void
test_cancel (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  run_cancelled_verify (fixture, 0, &error);
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
}

static void
test_cancel_abort_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  g_test_expect_message (DRIVER_DOMAIN, G_LOG_LEVEL_WARNING, "*Abort after cancellation failed*");
  run_cancelled_verify (fixture, G_USB_DEVICE_ERROR_IO, &error);
  g_test_assert_expected_messages ();
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
}

static void
test_cancel_before_scan (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) print = make_print (fixture->device, TEST_UID);
  g_autoptr(GCancellable) cancellable = g_cancellable_new ();
  g_autoptr(GError) error = NULL;
  gboolean matched = TRUE;

  expect_out ("40 ff 04");
  expect_reply ("40 01");
  after_last_step (cancel_now, cancellable);
  expect_mode ();
  expect_drain_empty ();

  g_assert_false (fp_device_verify_sync (fixture->device, print, cancellable, NULL, NULL,
                                         &matched, NULL, &error));
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
}

static void
identify (Fixture *fixture, const char *reply_uid, const char *expected_uid)
{
  g_autoptr(GPtrArray) gallery = g_ptr_array_new_with_free_func (g_object_unref);
  g_autoptr(FpPrint) match = NULL;
  g_autoptr(FpPrint) scanned = NULL;
  g_autoptr(GError) error = NULL;

  g_ptr_array_add (gallery, make_print (fixture->device, OTHER_UID));
  g_ptr_array_add (gallery, make_print (fixture->device, TEST_UID));

  script_identify (2);
  expect_scan ("40 01");
  expect_out ("40 ff 12 01");
  expect_reply_info (reply_uid, ELAN_LEGACY_REPLY_MAX);

  g_assert_true (fp_device_identify_sync (fixture->device, gallery, NULL, NULL, NULL,
                                          &match, &scanned, &error));
  g_assert_no_error (error);
  g_assert_nonnull (scanned);
  if (expected_uid)
    {
      g_assert_nonnull (match);
      g_assert_cmpstr (fp_print_get_description (match), ==, expected_uid);
    }
  else
    {
      g_assert_null (match);
    }
}

static void
test_identify_match (Fixture *fixture, gconstpointer data)
{
  identify (fixture, TEST_UID, TEST_UID);
}

static void
test_identify_not_in_gallery (Fixture *fixture, gconstpointer data)
{
  identify (fixture, "FP1-20261128-2-55555555-stranger", NULL);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

#define ADD(path, test) \
  g_test_add ("/elanmoc_legacy/" path, Fixture, NULL, fixture_setup_open, test, fixture_teardown); \
  g_test_add ("/elanmoc_legacy/firmware-0302/" path, Fixture, &firmware_0302, fixture_setup_open, test, fixture_teardown)

  ADD ("verify/match", test_match);
  ADD ("verify/finger-status", test_finger_status);
  ADD ("verify/match-short-info", test_match_short_info);
  ADD ("verify/no-match", test_no_match);
  ADD ("verify/other-identity", test_other_identity);
  ADD ("verify/foreign-record", test_foreign_record);
  ADD ("verify/empty-identity", test_empty_identity);
  ADD ("verify/empty-sensor", test_empty_sensor);
  ADD ("verify/retry-center", test_retry_center);
  ADD ("verify/retry-remove", test_retry_remove);
  ADD ("verify/retry-general", test_retry_general);
  ADD ("verify/stale-replies", test_stale_replies);
  ADD ("verify/stale-flood", test_stale_flood);
  ADD ("verify/scan-empty-packets", test_scan_empty_packets);
  ADD ("verify/scan-transport-error", test_scan_transport_error);
  ADD ("verify/info-transport-error", test_info_transport_error);
  ADD ("verify/cancel", test_cancel);
  ADD ("verify/cancel-abort-fails", test_cancel_abort_fails);
  ADD ("verify/cancel-before-scan", test_cancel_before_scan);
  ADD ("identify/match", test_identify_match);
  ADD ("identify/not-in-gallery", test_identify_not_in_gallery);

  return g_test_run ();
}
