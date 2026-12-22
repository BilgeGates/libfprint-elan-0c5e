/*
 * ELAN 04f3:0c5e driver tests: enrollment and deletion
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

typedef struct
{
  gint accepted;
  gint retries;
} Progress;

static void
on_progress (FpDevice *device,
             gint      completed_stages,
             FpPrint  *print,
             gpointer  user_data,
             GError   *error)
{
  Progress *progress = user_data;

  if (error)
    {
      g_assert_error (error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_CENTER_FINGER);
      progress->retries++;
    }
  else
    {
      g_assert_cmpint (completed_stages, ==, progress->accepted + 1);
      progress->accepted = completed_stages;
    }
}

static FpPrint *
new_template (FpDevice *device, const char *username)
{
  FpPrint *template = g_object_ref_sink (fp_print_new (device));

  fp_print_set_username (template, username);
  fp_print_set_finger (template, FP_FINGER_RIGHT_INDEX);
  return template;
}

static void
expect_stage (guint count, guint stage, const char *reply)
{
  g_autofree gchar *frame = g_strdup_printf ("40 ff 01 %02x 09 %02x 00", count, stage);

  expect_out (frame);
  expect_scan (reply);
}

static void
test_enroll (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = new_template (fixture->device, "tester");
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;
  Progress progress = { 0 };

  expect_out ("40 ff 04");
  expect_reply ("40 02");
  expect_drain_empty ();
  for (guint stage = 0; stage < ELAN_LEGACY_ENROLL_STAGES; stage++)
    {
      if (stage == 3)
        expect_stage (2, stage, "40 41");
      expect_stage (2, stage, "40 00");
    }
  expect_out_identity (0x11);
  expect_reply ("40 00");

  print = fp_device_enroll_sync (fixture->device, template, NULL, on_progress, &progress, &error);
  g_assert_no_error (error);
  g_assert_nonnull (print);

  g_assert_cmpint (progress.accepted, ==, ELAN_LEGACY_ENROLL_STAGES);
  g_assert_cmpint (progress.retries, ==, 1);
  g_assert_true (fp_print_get_device_stored (print));
  g_assert_cmpstr (fp_print_get_description (print), ==, captured_identity ());
  g_assert_cmpstr (fp_print_get_username (print), ==, "tester");
  g_assert_cmpint (fp_print_get_finger (print), ==, FP_FINGER_RIGHT_INDEX);
}

/* A client may leave finger, username and date unset; libfprint allows it. */
static void
test_enroll_no_metadata (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = g_object_ref_sink (fp_print_new (fixture->device));
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 04");
  expect_reply ("40 00");
  expect_drain_empty ();
  for (guint stage = 0; stage < ELAN_LEGACY_ENROLL_STAGES; stage++)
    expect_stage (0, stage, "40 00");
  expect_out_identity (0x11);
  expect_reply ("40 00");

  print = fp_device_enroll_sync (fixture->device, template, NULL, NULL, NULL, &error);
  g_assert_no_error (error);
  g_assert_nonnull (print);
  g_assert_cmpstr (captured_identity (), ==, "FP1-00000000-0-00000000-nobody");
  g_assert_cmpstr (fp_print_get_description (print), ==, captured_identity ());
}

static void
test_enroll_full (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = new_template (fixture->device, "tester");
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 04");
  expect_reply ("40 0a");

  print = fp_device_enroll_sync (fixture->device, template, NULL, NULL, NULL, &error);
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_FULL);
  g_assert_null (print);
}

static void
test_enroll_commit_refused (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = new_template (fixture->device, "tester");
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 04");
  expect_reply ("40 00");
  expect_drain_empty ();
  for (guint stage = 0; stage < ELAN_LEGACY_ENROLL_STAGES; stage++)
    expect_stage (0, stage, "40 00");
  expect_out_identity (0x11);
  expect_reply ("40 01");

  print = fp_device_enroll_sync (fixture->device, template, NULL, NULL, NULL, &error);
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_assert_null (print);
}

static void
cancel_now (gpointer cancellable)
{
  g_assert_true (scan_is_held ());
  g_cancellable_cancel (cancellable);
}

static void
test_enroll_cancel (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = new_template (fixture->device, "tester");
  g_autoptr(GCancellable) cancellable = g_cancellable_new ();
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 04");
  expect_reply ("40 00");
  expect_drain_empty ();
  expect_stage (0, 0, "40 00");
  expect_out ("40 ff 01 00 09 01 00");
  expect_scan_hold ();
  after_last_step (cancel_now, cancellable);
  expect_out ("40 ff 02");

  print = fp_device_enroll_sync (fixture->device, template, cancellable, NULL, NULL, &error);
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
  g_assert_null (print);
}

static void
test_enroll_identity_too_long (Fixture *fixture, gconstpointer data)
{
  g_autofree gchar *username = g_strnfill (40, 'x');

  g_autoptr(FpPrint) template = new_template (fixture->device, username);
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;

  print = fp_device_enroll_sync (fixture->device, template, NULL, NULL, NULL, &error);
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID);
  g_assert_null (print);
}

static gboolean
delete (Fixture *fixture, const char *uid, GError **error)
{
  g_autoptr(FpPrint) print = make_print (fixture->device, uid);

  return fp_device_delete_print_sync (fixture->device, print, NULL, error);
}

static void
expect_delete (const char *ack)
{
  g_autofree gchar *frame = identity_hex (0x13, TEST_UID);

  expect_out ("40 ff 04");
  expect_reply ("40 02");
  expect_out (frame);
  expect_reply (ack);
}

static void
test_delete (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_delete ("40 00");
  expect_out ("40 ff 04");
  expect_reply ("40 01");

  g_assert_true (delete (fixture, TEST_UID, &error));
  g_assert_no_error (error);
}

/* fprintd refuses to re-enroll a finger whose old print fails to delete. */
static void
test_delete_not_found (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_delete ("40 fe");

  g_assert_true (delete (fixture, TEST_UID, &error));
  g_assert_no_error (error);
}

static void
test_delete_count_unchanged (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_delete ("40 00");
  expect_out ("40 ff 04");
  expect_reply ("40 02");

  g_assert_false (delete (fixture, TEST_UID, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_delete_sensor_empty (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 04");
  expect_reply ("40 00");

  g_assert_true (delete (fixture, TEST_UID, &error));
  g_assert_no_error (error);
}

static void
test_delete_foreign_print (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  g_assert_false (delete (fixture, "WIN-S-1-5-21-0000000000-000", &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID);
}

static void
test_delete_unknown_print_format (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) print = make_print_full (fixture->device, 1, TEST_UID);
  g_autoptr(GError) error = NULL;

  g_assert_false (fp_device_delete_print_sync (fixture->device, print, NULL, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID);
}

static void
test_clear (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 98");
  expect_reply ("40 00");
  expect_release ();
  script_open (0);

  g_assert_true (fp_device_clear_storage_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);
}

static void
test_clear_refused (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 98");
  expect_reply ("40 01");

  g_assert_false (fp_device_clear_storage_sync (fixture->device, NULL, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_clear_prints_remain (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 98");
  expect_reply ("40 00");
  expect_release ();
  script_open (2);

  g_assert_false (fp_device_clear_storage_sync (fixture->device, NULL, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_clear_reinit_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 98");
  expect_reply ("40 00");
  expect_release ();
  expect_reset_error (G_USB_DEVICE_ERROR_NO_DEVICE);

  g_assert_false (fp_device_clear_storage_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NO_DEVICE);

  /* The interface is no longer claimed, so close must not release it. */
  g_clear_error (&error);
  expect_out ("40 ff 02");
  g_assert_true (fp_device_close_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);
}

/* After a failed initialization the next action starts with a full one. */
static void
test_clear_reinit_retried (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = new_template (fixture->device, "tester");
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 98");
  expect_reply ("40 00");
  expect_release ();
  script_init_start ();
  expect_out_error ("40 ff 00", G_USB_DEVICE_ERROR_IO);
  g_assert_false (fp_device_clear_storage_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_IO);
  g_clear_error (&error);

  expect_release ();
  script_open (ELAN_LEGACY_MAX_PRINTS);
  expect_out ("40 ff 04");
  expect_reply ("40 0a");
  print = fp_device_enroll_sync (fixture->device, template, NULL, NULL, NULL, &error);
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_FULL);
  g_assert_null (print);
}

static void
test_clear_transport_error (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out_error ("40 ff 98", G_USB_DEVICE_ERROR_IO);

  g_assert_false (fp_device_clear_storage_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_IO);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

#define ADD(path, test) \
  g_test_add ("/elanmoc_legacy/" path, Fixture, NULL, fixture_setup_open, test, fixture_teardown)

  ADD ("enroll/ok", test_enroll);
  ADD ("enroll/no-metadata", test_enroll_no_metadata);
  ADD ("enroll/full", test_enroll_full);
  ADD ("enroll/commit-refused", test_enroll_commit_refused);
  ADD ("enroll/cancel", test_enroll_cancel);
  ADD ("enroll/identity-too-long", test_enroll_identity_too_long);
  ADD ("delete/ok", test_delete);
  ADD ("delete/not-found", test_delete_not_found);
  ADD ("delete/count-unchanged", test_delete_count_unchanged);
  ADD ("delete/sensor-empty", test_delete_sensor_empty);
  ADD ("delete/foreign-print", test_delete_foreign_print);
  ADD ("delete/unknown-print-format", test_delete_unknown_print_format);
  ADD ("clear/ok", test_clear);
  ADD ("clear/refused", test_clear_refused);
  ADD ("clear/prints-remain", test_clear_prints_remain);
  ADD ("clear/transport-error", test_clear_transport_error);
  ADD ("clear/reinit-fails", test_clear_reinit_fails);
  ADD ("clear/reinit-retried", test_clear_reinit_retried);

  return g_test_run ();
}
