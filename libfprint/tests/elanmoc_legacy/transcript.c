/*
 * Scripted USB transcript for the ELAN 04f3:0c5e driver tests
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

#include <libusb.h>

#include "harness.h"
#include "drivers/elanmoc_legacy/elanmoc_legacy.h"
#include "drivers/elanmoc_legacy/elanmoc_legacy_proto.h"

typedef enum {
  STEP_OUT,
  STEP_OUT_IDENTITY,
  STEP_REPLY,
  STEP_SCAN,
  STEP_DRAIN,
  STEP_RESET,
  STEP_CLAIM,
  STEP_RELEASE,
} StepKind;

typedef struct
{
  StepKind kind;
  guint8   bytes[ELAN_LEGACY_FRAME_MAX];
  gsize    len;
  gint     error;
  gboolean hold;
  StepHook hook;
  gpointer hook_data;
} Step;

static GArray *script;
static const char *firmware_reply = "30 14";
static const char *mode_command = "40 ff 14 03";

const TestFirmware firmware_0302 = { "03 02", "40 ff 14 00" };
static guint next_step;

#define RESET_DELAY_SLACK_MS 50

static gint64 reset_time;
static gchar *identity;
static GTask *held_task;
static guint8 *held_buffer;
static gsize held_length;

/* Physical USB must never be touched by these tests. */
G_GNUC_NORETURN int
libusb_init (libusb_context **context)
{
  g_error ("libusb_init() called from an offline test");
}

static gsize
parse_hex (const char *hex, guint8 *out, gsize max)
{
  g_auto(GStrv) parts = g_strsplit (hex, " ", -1);
  gsize n = 0;

  for (gchar **part = parts; *part; part++)
    {
      gchar *end = NULL;
      guint64 value;

      if (**part == '\0')
        continue;
      g_assert_cmpuint (n, <, max);
      value = g_ascii_strtoull (*part, &end, 16);
      g_assert_true (*end == '\0' && value <= 0xff);
      out[n++] = value;
    }
  return n;
}

static gchar *
format_hex (const guint8 *data, gsize len)
{
  GString *str = g_string_new (NULL);

  for (gsize i = 0; i < len; i++)
    g_string_append_printf (str, i ? " %02x" : "%02x", data[i]);
  return g_string_free (str, FALSE);
}

static Step *
add_step (StepKind kind, const char *hex)
{
  Step step = { .kind = kind };

  if (!script)
    script = g_array_new (FALSE, FALSE, sizeof (Step));
  if (hex)
    step.len = parse_hex (hex, step.bytes, sizeof (step.bytes));
  g_array_append_val (script, step);
  return &g_array_index (script, Step, script->len - 1);
}

void
expect_out (const char *hex)
{
  add_step (STEP_OUT, hex);
}

void
expect_out_identity (guint8 op)
{
  add_step (STEP_OUT_IDENTITY, NULL)->bytes[0] = op;
}

const char *
captured_identity (void)
{
  return identity;
}

gchar *
identity_hex (guint8 op, const char *uid)
{
  guint8 frame[ELAN_LEGACY_FRAME_MAX] = { 0x40, 0xff, op };
  gsize uid_len = strlen (uid);

  g_assert_cmpuint (uid_len, <=, ELAN_LEGACY_UID_MAX);
  frame[7] = uid_len;
  memcpy (frame + 8, uid, uid_len);
  return format_hex (frame, sizeof (frame));
}

static void
check_identity (const Step *step, const guint8 *frame, gsize len)
{
  const guint8 header[] = { 0x40, 0xff, step->bytes[0], 0x00, 0x00, 0x00, 0x00 };
  gsize uid_len;

  g_assert_cmpuint (len, ==, ELAN_LEGACY_FRAME_MAX);
  g_assert_cmpmem (frame, sizeof (header), header, sizeof (header));
  uid_len = frame[7];
  g_assert_true (elan_legacy_uid_valid (frame + 8, uid_len));
  for (gsize i = 8 + uid_len; i < len; i++)
    g_assert_cmpuint (frame[i], ==, 0);

  g_free (identity);
  identity = g_strndup ((const gchar *) frame + 8, uid_len);
}

void
expect_out_error (const char *hex, gint code)
{
  add_step (STEP_OUT, hex)->error = code;
}

void
expect_reply (const char *hex)
{
  add_step (STEP_REPLY, hex);
}

void
expect_reply_error (gint code)
{
  add_step (STEP_REPLY, NULL)->error = code;
}

void
expect_reply_info (const char *uid, gsize len)
{
  Step *step = add_step (STEP_REPLY, "40 00");
  gsize uid_len = strlen (uid);

  g_assert_cmpuint (7 + uid_len, <=, len);
  g_assert_cmpuint (len, <=, sizeof (step->bytes));
  step->bytes[6] = uid_len;
  memcpy (step->bytes + 7, uid, uid_len);
  step->len = len;
}

void
expect_scan (const char *hex)
{
  add_step (STEP_SCAN, hex);
}

void
expect_scan_hold (void)
{
  add_step (STEP_SCAN, NULL)->hold = TRUE;
}

void
expect_scan_error (gint code)
{
  add_step (STEP_SCAN, NULL)->error = code;
}

void
expect_reset (void)
{
  add_step (STEP_RESET, NULL);
}

void
expect_reset_error (gint code)
{
  add_step (STEP_RESET, NULL)->error = code;
}

void
expect_claim (void)
{
  add_step (STEP_CLAIM, NULL);
}

void
expect_claim_error (gint code)
{
  add_step (STEP_CLAIM, NULL)->error = code;
}

void
expect_release (void)
{
  add_step (STEP_RELEASE, NULL);
}

void
expect_release_error (gint code)
{
  add_step (STEP_RELEASE, NULL)->error = code;
}

void
expect_drain_empty (void)
{
  add_step (STEP_DRAIN, NULL)->error = G_USB_DEVICE_ERROR_TIMED_OUT;
}

void
expect_drain_stale (const char *hex)
{
  add_step (STEP_DRAIN, hex);
}

void
after_last_step (StepHook hook, gpointer data)
{
  Step *step;

  g_assert_nonnull (script);
  g_assert_cmpuint (script->len, >, 0);
  step = &g_array_index (script, Step, script->len - 1);
  step->hook = hook;
  step->hook_data = data;
}

void
script_firmware (const char *version, const char *mode)
{
  firmware_reply = version;
  mode_command = mode;
}

void
expect_firmware (void)
{
  expect_out ("40 19");
  expect_reply (firmware_reply);
}

void
expect_mode_out (void)
{
  expect_out (mode_command);
}

void
expect_mode (void)
{
  expect_mode_out ();
  expect_reply ("40 00");
}

void
script_init_start (void)
{
  expect_reset ();
  expect_claim ();
}

void
script_handshake (guint count)
{
  g_autofree gchar *count_reply = g_strdup_printf ("40 %02x", count);

  expect_out ("40 ff 00");
  expect_reply ("40 03");
  expect_firmware ();
  expect_mode ();
  expect_out ("00 0c");
  expect_reply ("4f 00 4f 00");
  expect_out ("40 ff 04");
  expect_reply (count_reply);
}

void
script_open (guint count)
{
  script_init_start ();
  script_handshake (count);
}

void
script_close (void)
{
  expect_out ("40 ff 02");
  expect_release ();
}

void
script_identify (guint count)
{
  g_autofree gchar *count_reply = g_strdup_printf ("40 %02x", count);

  expect_out ("40 ff 04");
  expect_reply (count_reply);
  expect_mode ();
  expect_drain_empty ();
  expect_out ("40 ff 03");
}

void
transcript_finish (void)
{
  guint total = script ? script->len : 0;

  if (next_step != total)
    g_error ("%u of %u scripted USB steps were not used", total - next_step, total);

  g_clear_pointer (&script, g_array_unref);
  next_step = 0;
  script_firmware ("30 14", "40 ff 14 03");

  g_assert_null (held_task);
  g_clear_pointer (&identity, g_free);
}

typedef struct
{
  StepHook hook;
  gpointer data;
} PendingHook;

static gboolean
run_hook (gpointer user_data)
{
  PendingHook *pending = user_data;

  pending->hook (pending->data);
  return G_SOURCE_REMOVE;
}

static void
queue_hook (const Step *step)
{
  PendingHook *pending;

  if (!step->hook)
    return;

  pending = g_new (PendingHook, 1);
  pending->hook = step->hook;
  pending->data = step->hook_data;
  g_idle_add_full (G_PRIORITY_DEFAULT, run_hook, pending, g_free);
}

static const char *
step_name (StepKind kind)
{
  switch (kind)
    {
    case STEP_OUT:
    case STEP_OUT_IDENTITY:
      return "OUT transfer";

    case STEP_REPLY:
    case STEP_SCAN:
    case STEP_DRAIN:
      return "IN transfer";

    case STEP_RESET:
      return "USB reset";

    case STEP_CLAIM:
      return "interface claim";

    case STEP_RELEASE:
      return "interface release";
    }
  g_assert_not_reached ();
}

/* Reset, claim and release are scripted steps like transfers. */
static gboolean
control_step (GUsbDevice *usb, StepKind kind, gint iface, GError **error)
{
  Step *step;

  g_assert_true (g_usb_device_is_emulated (usb));
  if (!script || next_step >= script->len)
    g_error ("Unexpected %s", step_name (kind));

  step = &g_array_index (script, Step, next_step++);
  if (step->kind != kind)
    g_error ("USB step %u: expected %s, driver did %s",
             next_step, step_name (step->kind), step_name (kind));
  g_assert_cmpint (iface, ==, 0);

  /* The firmware must get its recovery time between reset and claim. libfprint
   * starts the timeout from the main loop iteration time, which can precede the
   * reset by a few milliseconds. */
  if (kind == STEP_RESET)
    reset_time = g_get_monotonic_time ();
  else if (kind == STEP_CLAIM)
    g_assert_cmpint (g_get_monotonic_time () - reset_time, >=,
                     (ELAN_LEGACY_RESET_DELAY_MS - RESET_DELAY_SLACK_MS) * G_TIME_SPAN_MILLISECOND);

  queue_hook (step);
  if (step->error)
    {
      g_set_error (error, G_USB_DEVICE_ERROR, step->error, "Scripted USB error");
      return FALSE;
    }
  return TRUE;
}

gboolean
g_usb_device_reset (GUsbDevice *usb, GError **error)
{
  return control_step (usb, STEP_RESET, 0, error);
}

gboolean
g_usb_device_claim_interface (GUsbDevice                   *usb,
                              gint                          iface,
                              GUsbDeviceClaimInterfaceFlags flags,
                              GError                      **error)
{
  return control_step (usb, STEP_CLAIM, iface, error);
}

gboolean
g_usb_device_release_interface (GUsbDevice                   *usb,
                                gint                          iface,
                                GUsbDeviceClaimInterfaceFlags flags,
                                GError                      **error)
{
  return control_step (usb, STEP_RELEASE, iface, error);
}

static void
return_step (GTask *task, const Step *step, guint8 *buffer, gsize length)
{
  if (step->error)
    {
      g_task_return_new_error (task, G_USB_DEVICE_ERROR, step->error, "Scripted USB error");
      return;
    }

  if (buffer)
    {
      g_assert_cmpuint (step->len, <=, length);
      memcpy (buffer, step->bytes, step->len);
    }
  g_task_return_int (task, step->len);
}

static gboolean
return_cancelled (gpointer task)
{
  g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "Scripted scan cancelled");
  g_object_unref (task);
  return G_SOURCE_REMOVE;
}

static void
held_cancelled (GCancellable *cancellable, gpointer unused)
{
  if (held_task)
    g_idle_add (return_cancelled, g_steal_pointer (&held_task));
}

gboolean
scan_is_held (void)
{
  return held_task != NULL;
}

void
scan_release (const char *hex)
{
  g_autoptr(GTask) task = g_steal_pointer (&held_task);
  guint8 bytes[ELAN_LEGACY_REPLY_MAX];
  gsize len;

  g_assert_nonnull (task);
  len = parse_hex (hex, bytes, sizeof (bytes));
  g_assert_cmpuint (len, <=, held_length);
  memcpy (held_buffer, bytes, len);
  g_task_return_int (task, len);
}

void
g_usb_device_bulk_transfer_async (GUsbDevice         *usb,
                                  guint8              endpoint,
                                  guint8             *buffer,
                                  gsize               length,
                                  guint               timeout,
                                  GCancellable       *cancellable,
                                  GAsyncReadyCallback callback,
                                  gpointer            user_data)
{
  g_autoptr(GTask) task = g_task_new (usb, cancellable, callback, user_data);
  g_autofree gchar *actual = NULL;
  Step *step;

  g_assert_true (g_usb_device_is_emulated (usb));

  actual = format_hex (buffer, endpoint & 0x80 ? 0 : length);
  if (!script || next_step >= script->len)
    g_error ("Unexpected USB transfer to endpoint %02x [%s]", endpoint, actual);

  step = &g_array_index (script, Step, next_step++);

  switch (step->kind)
    {
    case STEP_RESET:
    case STEP_CLAIM:
    case STEP_RELEASE:
      g_error ("USB step %u: expected %s, driver sent a transfer to endpoint %02x [%s]",
               next_step, step_name (step->kind), endpoint, actual);

    case STEP_OUT:
      {
        g_autofree gchar *expected = format_hex (step->bytes, step->len);

        g_assert_cmpuint (endpoint, ==, ELAN_LEGACY_EP_CMD_OUT);
        if (g_strcmp0 (expected, actual) != 0)
          g_error ("USB step %u: expected OUT [%s], driver sent [%s]",
                   next_step, expected, actual);
        g_assert_cmpuint (timeout, ==, ELAN_LEGACY_CMD_TIMEOUT_MS);
        g_assert_null (cancellable);
        return_step (task, step, NULL, length);
        break;
      }

    case STEP_OUT_IDENTITY:
      g_assert_cmpuint (endpoint, ==, ELAN_LEGACY_EP_CMD_OUT);
      g_assert_cmpuint (timeout, ==, ELAN_LEGACY_CMD_TIMEOUT_MS);
      g_assert_null (cancellable);
      check_identity (step, buffer, length);
      g_task_return_int (task, length);
      break;

    case STEP_REPLY:
      g_assert_cmpuint (endpoint, ==, ELAN_LEGACY_EP_CMD_IN);
      g_assert_cmpuint (timeout, ==, ELAN_LEGACY_CMD_TIMEOUT_MS);
      g_assert_null (cancellable);
      return_step (task, step, buffer, length);
      break;

    case STEP_SCAN:
      g_assert_cmpuint (endpoint, ==, ELAN_LEGACY_EP_SCAN_IN);
      g_assert_cmpuint (timeout, ==, 0);
      g_assert_nonnull (cancellable);
      if (step->hold)
        {
          g_assert_null (held_task);
          held_task = g_object_ref (task);
          held_buffer = buffer;
          held_length = length;
          g_cancellable_connect (cancellable, G_CALLBACK (held_cancelled), NULL, NULL);
        }
      else
        {
          return_step (task, step, buffer, length);
        }
      break;

    case STEP_DRAIN:
      g_assert_cmpuint (endpoint, ==, ELAN_LEGACY_EP_SCAN_IN);
      g_assert_cmpuint (timeout, ==, ELAN_LEGACY_DRAIN_TIMEOUT_MS);
      g_assert_null (cancellable);
      return_step (task, step, buffer, length);
      break;
    }

  queue_hook (step);
}
