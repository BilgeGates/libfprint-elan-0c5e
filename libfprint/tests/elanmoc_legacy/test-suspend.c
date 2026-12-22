/*
 * ELAN 04f3:0c5e driver tests: system suspend and resume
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
#include "drivers/elanmoc_legacy/elanmoc_legacy_proto.h"

#define DRIVER_DOMAIN "libfprint-elanmoc_legacy"

/* The lock screen case: a verification is waiting when the system sleeps. */
typedef struct
{
  FpDevice     *device;
  GCancellable *cancellable;
  GAsyncResult *verify;
  GAsyncResult *suspend;
} Run;

static void
request_suspend (gpointer data)
{
  Run *run = data;

  fp_device_suspend (run->device, NULL, store_result, &run->suspend);
}

static void
start_verify (Run *run, FpDevice *device)
{
  g_autoptr(FpPrint) print = make_print (device, TEST_UID);

  run->device = device;
  run->cancellable = g_cancellable_new ();
  fp_device_verify (device, print, run->cancellable, NULL, NULL, NULL, store_result, &run->verify);
}

static void
finish_suspend (Run *run, gboolean expect_success)
{
  g_autoptr(GError) error = NULL;

  wait_result (&run->suspend);
  g_assert_cmpint (fp_device_suspend_finish (run->device, run->suspend, &error), ==, expect_success);
  if (expect_success)
    g_assert_no_error (error);
  else
    g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_NOT_SUPPORTED);
  g_clear_object (&run->suspend);
}

static void
resume (FpDevice *device)
{
  g_autoptr(GError) error = NULL;

  g_assert_true (fp_device_resume_sync (device, NULL, &error));
  g_assert_no_error (error);
}

static gboolean
finish_verify (Run *run, gboolean *matched, GError **error)
{
  gboolean ok;

  wait_result (&run->verify);
  ok = fp_device_verify_finish (run->device, run->verify, matched, NULL, error);
  g_clear_object (&run->verify);
  g_clear_object (&run->cancellable);
  return ok;
}

/* The sensor loses its scan state in USB suspend, so resume starts from a reset. */
static void
expect_reinit (void)
{
  expect_release ();
  script_open (1);
}

static void
expect_match_after_resume (void)
{
  expect_reinit ();
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info (TEST_UID, ELAN_LEGACY_REPLY_MAX);
}

static void
assert_matched (Run *run)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = FALSE;

  g_assert_true (finish_verify (run, &matched, &error));
  g_assert_no_error (error);
  g_assert_true (matched);
}

static void
test_idle (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  g_assert_true (fp_device_suspend_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);
  resume (fixture->device);
}

static void
test_during_scan (Fixture *fixture, gconstpointer data)
{
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);
  run_pending ();
  g_assert_null (run.verify);

  expect_match_after_resume ();
  resume (fixture->device);
  assert_matched (&run);
}

static void
test_before_scan (Fixture *fixture, gconstpointer data)
{
  Run run = { 0 };

  expect_out ("40 ff 04");
  expect_reply ("40 01");
  after_last_step (request_suspend, &run);
  expect_mode ();
  expect_drain_empty ();

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);
  run_pending ();
  g_assert_null (run.verify);

  expect_match_after_resume ();
  resume (fixture->device);
  assert_matched (&run);
}

static void
test_abort_fails (Fixture *fixture, gconstpointer data)
{
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out_error ("40 ff 02", G_USB_DEVICE_ERROR_IO);

  g_test_expect_message (DRIVER_DOMAIN, G_LOG_LEVEL_WARNING, "*Abort before suspend failed*");
  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);
  g_test_assert_expected_messages ();

  expect_match_after_resume ();
  resume (fixture->device);
  assert_matched (&run);
}

static void
test_cancel_while_suspended (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = TRUE;
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);
  g_cancellable_cancel (run.cancellable);
  run_pending ();
  g_assert_null (run.verify);

  resume (fixture->device);
  g_assert_false (finish_verify (&run, &matched, &error));
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
  g_assert_false (matched);
}

static void
test_after_match (Fixture *fixture, gconstpointer data)
{
  Run run = { 0 };

  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  after_last_step (request_suspend, &run);
  expect_reply_info (TEST_UID, ELAN_LEGACY_REPLY_MAX);

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);
  assert_matched (&run);
  resume (fixture->device);
}

static void
test_device_lost_on_resume (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = TRUE;
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);

  expect_release_error (G_USB_DEVICE_ERROR_NO_DEVICE);
  expect_reset_error (G_USB_DEVICE_ERROR_NO_DEVICE);
  resume (fixture->device);
  g_assert_false (finish_verify (&run, &matched, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NO_DEVICE);

  /* The interface was never claimed again, so close must not release it. */
  g_clear_error (&error);
  expect_out_error ("40 ff 02", G_USB_DEVICE_ERROR_NO_DEVICE);
  g_assert_false (fp_device_close_sync (fixture->device, NULL, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NO_DEVICE);
}

/* A failed initialization after resume is retried by the next verification. */
static void
test_reinit_fails (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = TRUE;
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);

  expect_release ();
  script_init_start ();
  expect_out ("40 ff 00");
  expect_reply ("40 03");
  expect_firmware ();
  expect_mode_out ();
  expect_reply_error (G_USB_DEVICE_ERROR_IO);
  resume (fixture->device);
  g_assert_false (finish_verify (&run, &matched, &error));
  g_assert_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_IO);
  g_assert_false (matched);

  expect_release ();
  script_open (1);
  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info (TEST_UID, ELAN_LEGACY_REPLY_MAX);
  start_verify (&run, fixture->device);
  assert_matched (&run);
}

static void
cancel_run (gpointer data)
{
  Run *run = data;

  g_cancellable_cancel (run->cancellable);
}

static void
test_cancel_during_reinit (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;
  gboolean matched = TRUE;
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);

  expect_release ();
  expect_reset ();
  after_last_step (cancel_run, &run);
  expect_claim ();
  script_handshake (1);
  resume (fixture->device);
  g_assert_false (finish_verify (&run, &matched, &error));
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
  g_assert_false (matched);
}

/* A wakeup event can abort the first suspend attempt; the retry hits the init. */
static void
test_suspend_during_reinit (Fixture *fixture, gconstpointer data)
{
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);

  expect_release ();
  expect_reset ();
  after_last_step (request_suspend, &run);
  expect_claim ();
  script_handshake (1);
  expect_out ("40 ff 04");
  expect_reply ("40 01");
  expect_mode ();
  expect_drain_empty ();
  resume (fixture->device);
  finish_suspend (&run, TRUE);
  run_pending ();
  g_assert_null (run.verify);

  expect_match_after_resume ();
  resume (fixture->device);
  assert_matched (&run);
}

static void
request_suspend_enroll (gpointer data)
{
  Run *run = data;

  g_assert_true (scan_is_held ());
  fp_device_suspend (run->device, NULL, store_result, &run->suspend);
}

static void
test_during_enroll (Fixture *fixture, gconstpointer data)
{
  g_autoptr(FpPrint) template = g_object_ref_sink (fp_print_new (fixture->device));
  g_autoptr(GAsyncResult) enrolled = NULL;
  g_autoptr(GAsyncResult) closed = NULL;
  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GError) error = NULL;
  Run run = { .device = fixture->device };

  fp_print_set_username (template, "tester");
  fp_print_set_finger (template, FP_FINGER_RIGHT_INDEX);

  expect_out ("40 ff 04");
  expect_reply ("40 00");
  expect_drain_empty ();
  expect_out ("40 ff 01 00 09 00 00");
  expect_scan_hold ();
  after_last_step (request_suspend_enroll, &run);
  expect_out ("40 ff 02");

  fp_device_enroll (fixture->device, template, NULL, NULL, NULL, NULL, store_result, &enrolled);
  print = fp_device_enroll_finish (fixture->device, wait_result (&enrolled), &error);
  g_assert_null (print);
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_BUSY);
  finish_suspend (&run, FALSE);

  g_clear_error (&error);
  fp_device_close (fixture->device, NULL, store_result, &closed);
  g_assert_false (fp_device_close_finish (fixture->device, wait_result (&closed), &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_BUSY);
  g_assert_true (fp_device_is_open (fixture->device));
  g_clear_error (&error);
  g_clear_object (&closed);

  resume (fixture->device);
  expect_out ("40 ff 02");
  expect_release ();
  fp_device_close (fixture->device, NULL, store_result, &closed);
  g_assert_true (fp_device_close_finish (fixture->device, wait_result (&closed), &error));
  g_assert_no_error (error);
  g_assert_false (fp_device_is_open (fixture->device));
}

/* Only the verification that spanned the sleep starts with a reset. */
static void
test_next_verify_after_resume (Fixture *fixture, gconstpointer data)
{
  Run run = { 0 };

  script_identify (1);
  expect_scan_hold ();
  after_last_step (request_suspend, &run);
  expect_out ("40 ff 02");

  start_verify (&run, fixture->device);
  finish_suspend (&run, TRUE);
  expect_match_after_resume ();
  resume (fixture->device);
  assert_matched (&run);

  script_identify (1);
  expect_scan ("40 00");
  expect_out ("40 ff 12 00");
  expect_reply_info (TEST_UID, ELAN_LEGACY_REPLY_MAX);
  start_verify (&run, fixture->device);
  assert_matched (&run);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

#define ADD(path, test) \
  g_test_add ("/elanmoc_legacy/suspend/" path, Fixture, NULL, fixture_setup_open, test, fixture_teardown); \
  g_test_add ("/elanmoc_legacy/firmware-0302/suspend/" path, Fixture, &firmware_0302, fixture_setup_open, test, fixture_teardown)

  ADD ("idle", test_idle);
  ADD ("during-scan", test_during_scan);
  ADD ("before-scan", test_before_scan);
  ADD ("abort-fails", test_abort_fails);
  ADD ("cancel-while-suspended", test_cancel_while_suspended);
  ADD ("after-match", test_after_match);
  ADD ("device-lost-on-resume", test_device_lost_on_resume);
  ADD ("reinit-fails", test_reinit_fails);
  ADD ("cancel-during-reinit", test_cancel_during_reinit);
  ADD ("suspend-during-reinit", test_suspend_during_reinit);
  ADD ("next-verify-after-resume", test_next_verify_after_resume);
  ADD ("during-enroll", test_during_enroll);

  return g_test_run ();
}
