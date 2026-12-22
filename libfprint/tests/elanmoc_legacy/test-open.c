/*
 * ELAN 04f3:0c5e driver tests: open, close and capabilities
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

/* A failure after the interface was claimed must release it again. */
static void
assert_open_fails (Fixture *fixture, GQuark domain, gint code)
{
  g_autoptr(GError) error = NULL;

  expect_release ();
  g_assert_false (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_error (error, domain, code);
  g_assert_false (fp_device_is_open (fixture->device));
}

static void
test_open (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  script_open (3);
  g_assert_true (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);

  g_assert_cmpstr (fp_device_get_driver (fixture->device), ==, "elanmoc_legacy");
  g_assert_cmpint (fp_device_get_nr_enroll_stages (fixture->device), ==, 9);
  g_assert_true (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_VERIFY));
  g_assert_true (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_IDENTIFY));
  g_assert_true (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_STORAGE));
  g_assert_true (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_STORAGE_DELETE));
  g_assert_true (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_STORAGE_CLEAR));
  g_assert_false (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_STORAGE_LIST));
  g_assert_false (fp_device_has_feature (fixture->device, FP_DEVICE_FEATURE_CAPTURE));
}

static void
test_open_ready_retry (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40 00");
  expect_out ("40 ff 00");
  expect_reply ("40 01");
  script_handshake (0);

  g_assert_true (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);
}

static void
test_open_never_ready (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  for (guint i = 0; i < ELAN_LEGACY_READY_RETRIES; i++)
    {
      expect_out ("40 ff 00");
      expect_reply ("40 00");
    }

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_GENERAL);
}

static void
test_open_firmware (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40 03");
  expect_out ("40 19");
  expect_reply ("30 15");

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_NOT_SUPPORTED);
}

static void
test_open_dimensions (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40 03");
  expect_firmware ();
  expect_mode ();
  expect_out ("00 0c");
  expect_reply ("50 00 50 00");

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_NOT_SUPPORTED);
}

static void
test_open_mode_refused (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40 03");
  expect_firmware ();
  expect_mode_out ();
  expect_reply ("40 01");

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_open_count_invalid (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40 03");
  expect_firmware ();
  expect_mode ();
  expect_out ("00 0c");
  expect_reply ("4f 00 4f 00");
  expect_out ("40 ff 04");
  expect_reply ("40 0b");

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_open_short_reply (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40");

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_open_transport_error (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out_error ("40 ff 00", G_USB_DEVICE_ERROR_IO);

  assert_open_fails (fixture, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_IO);
}

static void
test_open_empty_packets (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  script_init_start ();
  expect_out ("40 ff 00");
  for (guint i = 0; i < ELAN_LEGACY_EMPTY_READS_MAX; i++)
    expect_reply ("");
  expect_reply ("40 03");
  expect_firmware ();
  expect_mode ();
  expect_out ("00 0c");
  expect_reply ("4f 00 4f 00");
  expect_out ("40 ff 04");
  expect_reply ("40 00");

  g_assert_true (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);
}

static void
test_open_too_many_empty_packets (Fixture *fixture, gconstpointer data)
{
  script_init_start ();
  expect_out ("40 ff 00");
  for (guint i = 0; i <= ELAN_LEGACY_EMPTY_READS_MAX; i++)
    expect_reply ("");

  assert_open_fails (fixture, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_close_abort_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out_error ("40 ff 02", G_USB_DEVICE_ERROR_IO);
  expect_release ();
  g_assert_false (fp_device_close_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_IO);
  g_assert_false (fp_device_is_open (fixture->device));
}

static void
test_close_release_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_out ("40 ff 02");
  expect_release_error (G_USB_DEVICE_ERROR_NO_DEVICE);
  g_assert_false (fp_device_close_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NO_DEVICE);
  g_assert_false (fp_device_is_open (fixture->device));
}

static void
test_open_reset_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_reset_error (G_USB_DEVICE_ERROR_NO_DEVICE);

  g_assert_false (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NO_DEVICE);
}

static void
test_open_claim_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  expect_reset ();
  expect_claim_error (G_USB_DEVICE_ERROR_BUSY);

  g_assert_false (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_BUSY);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

#define ADD(path, setup, test) \
  g_test_add ("/elanmoc_legacy/" path, Fixture, NULL, setup, test, fixture_teardown)

  ADD ("open/ok", fixture_setup, test_open);
  g_test_add ("/elanmoc_legacy/firmware-0302/open/ok", Fixture, &firmware_0302,
              fixture_setup, test_open, fixture_teardown);
  g_test_add ("/elanmoc_legacy/firmware-0302/open/mode-refused", Fixture, &firmware_0302,
              fixture_setup, test_open_mode_refused, fixture_teardown);
  ADD ("open/ready-retry", fixture_setup, test_open_ready_retry);
  ADD ("open/never-ready", fixture_setup, test_open_never_ready);
  ADD ("open/firmware-unsupported", fixture_setup, test_open_firmware);
  ADD ("open/dimensions-unsupported", fixture_setup, test_open_dimensions);
  ADD ("open/mode-refused", fixture_setup, test_open_mode_refused);
  ADD ("open/count-invalid", fixture_setup, test_open_count_invalid);
  ADD ("open/short-reply", fixture_setup, test_open_short_reply);
  ADD ("open/transport-error", fixture_setup, test_open_transport_error);
  ADD ("open/empty-packets", fixture_setup, test_open_empty_packets);
  ADD ("open/too-many-empty-packets", fixture_setup, test_open_too_many_empty_packets);
  ADD ("open/reset-fails", fixture_setup, test_open_reset_fails);
  ADD ("open/claim-fails", fixture_setup, test_open_claim_fails);
  ADD ("close/abort-fails", fixture_setup_open, test_close_abort_fails);
  ADD ("close/release-fails", fixture_setup_open, test_close_release_fails);

  return g_test_run ();
}
