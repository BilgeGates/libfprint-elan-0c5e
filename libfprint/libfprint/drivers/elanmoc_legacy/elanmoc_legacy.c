/*
 * ELAN 04f3:0c5e (firmware 0x3014) match-on-chip driver for libfprint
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

#define FP_COMPONENT "elanmoc_legacy"

#include "drivers_api.h"
#include "elanmoc_legacy.h"
#include "elanmoc_legacy_proto.h"

/*
 * The sensor stores templates and matches on chip. The host keeps one
 * identity string per print; after a match the identity of the matched slot
 * is read back and compared with the host's reference.
 */

typedef void (*ReplyCallback) (FpiDeviceElanmocLegacy *self,
                               const guint8           *reply,
                               gsize                   len,
                               GError                 *error);

typedef gboolean (*ReplyCheck) (const guint8 *reply,
                                gsize         len,
                                GError      **error);

typedef enum {
  EXCHANGE_COMMAND,
  EXCHANGE_SCAN,
  EXCHANGE_DRAIN,
} ExchangeKind;

typedef struct
{
  ExchangeKind  kind;
  gsize         reply_len;
  ReplyCallback callback;
  ReplyCheck    check;
  guint         empty_reads;
} Exchange;

enum init_states {
  INIT_RESET,
  INIT_CLAIM,
  INIT_READY,
  INIT_MODE,
  INIT_FIRMWARE,
  INIT_DIMENSIONS,
  INIT_COUNT,
  INIT_NUM_STATES,
};

enum identify_states {
  IDENTIFY_INIT,
  IDENTIFY_COUNT,
  IDENTIFY_MODE,
  IDENTIFY_DRAIN,
  IDENTIFY_SCAN,
  IDENTIFY_INFO,
  IDENTIFY_NUM_STATES,
};

enum enroll_states {
  ENROLL_COUNT,
  ENROLL_DRAIN,
  ENROLL_SCAN,
  ENROLL_COMMIT,
  ENROLL_NUM_STATES,
};

enum delete_states {
  DELETE_COUNT_BEFORE,
  DELETE_SEND,
  DELETE_COUNT_AFTER,
  DELETE_CHECK,
  DELETE_NUM_STATES,
};

enum clear_states {
  CLEAR_SEND,
  CLEAR_INIT,
  CLEAR_CHECK,
  CLEAR_NUM_STATES,
};

struct _FpiDeviceElanmocLegacy
{
  FpDevice      parent;

  FpiSsm       *task_ssm;
  GCancellable *scan_cancellable;
  gboolean      claimed;
  gboolean      needs_init;
  gboolean      scanning;
  gboolean      suspend_requested;
  gboolean      suspended;

  guint         count;
  guint         count_before;
  guint         ready_tries;
  guint         drained;
  guint         stage;
  guint         slot;

  guint8        uid[ELAN_LEGACY_UID_MAX];
  gsize         uid_len;
};

G_DEFINE_TYPE (FpiDeviceElanmocLegacy, fpi_device_elanmoc_legacy, FP_TYPE_DEVICE)

static const FpIdEntry id_table[] = {
  { .vid = 0x04f3, .pid = 0x0c5e, },
  { .vid = 0, .pid = 0, .driver_data = 0 },
};

/* USB exchange: an optional command frame, then an optional reply. */

static void
exchange_finish (FpiDeviceElanmocLegacy *self,
                 Exchange               *exchange,
                 const guint8           *reply,
                 gsize                   len,
                 GError                 *error)
{
  ReplyCallback callback = exchange->callback;
  ReplyCheck check = exchange->check;

  if (exchange->kind == EXCHANGE_SCAN)
    self->scanning = FALSE;

  g_free (exchange);

  if (!check)
    {
      callback (self, reply, len, error);
      return;
    }

  if (!error)
    check (reply, len, &error);

  if (error)
    fpi_ssm_mark_failed (self->task_ssm, error);
  else
    fpi_ssm_next_state (self->task_ssm);
}

static void exchange_read (FpiDeviceElanmocLegacy *self,
                           Exchange               *exchange);

static void
exchange_read_cb (FpiUsbTransfer *transfer,
                  FpDevice       *device,
                  gpointer        user_data,
                  GError         *error)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  Exchange *exchange = user_data;

  if (!error && transfer->actual_length == 0 &&
      exchange->kind != EXCHANGE_DRAIN &&
      exchange->empty_reads++ < ELAN_LEGACY_EMPTY_READS_MAX)
    {
      exchange_read (self, exchange);
      return;
    }

  exchange_finish (self, exchange, transfer->buffer, transfer->actual_length, error);
}

static void
exchange_read (FpiDeviceElanmocLegacy *self, Exchange *exchange)
{
  FpiUsbTransfer *transfer = fpi_usb_transfer_new (FP_DEVICE (self));
  GCancellable *cancellable = NULL;
  guint8 endpoint = ELAN_LEGACY_EP_CMD_IN;
  guint timeout = ELAN_LEGACY_CMD_TIMEOUT_MS;

  switch (exchange->kind)
    {
    case EXCHANGE_SCAN:
      endpoint = ELAN_LEGACY_EP_SCAN_IN;
      cancellable = self->scan_cancellable;
      timeout = 0;
      break;

    case EXCHANGE_DRAIN:
      endpoint = ELAN_LEGACY_EP_SCAN_IN;
      timeout = ELAN_LEGACY_DRAIN_TIMEOUT_MS;
      break;

    case EXCHANGE_COMMAND:
      break;
    }

  fpi_usb_transfer_fill_bulk (transfer, endpoint, exchange->reply_len);
  fpi_usb_transfer_submit (transfer, timeout, cancellable, exchange_read_cb, exchange);
}

static void
exchange_sent_cb (FpiUsbTransfer *transfer,
                  FpDevice       *device,
                  gpointer        user_data,
                  GError         *error)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  Exchange *exchange = user_data;

  if (error || exchange->reply_len == 0)
    {
      exchange_finish (self, exchange, NULL, 0, error);
      return;
    }

  exchange_read (self, exchange);
}

/*
 * Every USB transaction goes through here. The reply is handed to @callback,
 * or, for plain request/response steps, checked by @check after which the
 * task state machine advances or fails.
 */
static void
exchange_full (FpiDeviceElanmocLegacy *self,
               const ElanLegacyFrame  *frame,
               ExchangeKind            kind,
               gsize                   reply_len,
               ReplyCallback           callback,
               ReplyCheck              check)
{
  Exchange *exchange = g_new0 (Exchange, 1);
  FpiUsbTransfer *transfer;

  g_assert (reply_len <= ELAN_LEGACY_REPLY_MAX);
  g_assert ((callback == NULL) != (check == NULL));

  exchange->kind = kind;
  exchange->reply_len = reply_len;
  exchange->callback = callback;
  exchange->check = check;

  if (kind == EXCHANGE_SCAN)
    {
      g_clear_object (&self->scan_cancellable);
      self->scan_cancellable = g_cancellable_new ();
      self->scanning = TRUE;
    }

  if (!frame)
    {
      exchange_read (self, exchange);
      return;
    }

  transfer = fpi_usb_transfer_new (FP_DEVICE (self));
  transfer->short_is_error = TRUE;
  fpi_usb_transfer_fill_bulk_full (transfer, ELAN_LEGACY_EP_CMD_OUT,
                                   g_memdup2 (frame->data, frame->len),
                                   frame->len, g_free);
  fpi_usb_transfer_submit (transfer, ELAN_LEGACY_CMD_TIMEOUT_MS, NULL,
                           exchange_sent_cb, exchange);
}

static void
exchange (FpiDeviceElanmocLegacy *self,
          const ElanLegacyFrame  *frame,
          ExchangeKind            kind,
          gsize                   reply_len,
          ReplyCallback           callback)
{
  exchange_full (self, frame, kind, reply_len, callback, NULL);
}

static void
exchange_checked (FpiDeviceElanmocLegacy *self,
                  const ElanLegacyFrame  *frame,
                  gsize                   reply_len,
                  ReplyCheck              check)
{
  exchange_full (self, frame, EXCHANGE_COMMAND, reply_len, NULL, check);
}

static void
exchange_command (FpiDeviceElanmocLegacy *self,
                  ElanLegacyOp            op,
                  gsize                   reply_len,
                  ReplyCallback           callback)
{
  ElanLegacyFrame frame;

  elan_legacy_frame_command (&frame, op);
  exchange (self, &frame, EXCHANGE_COMMAND, reply_len, callback);
}

/* Shared helpers */

static GError *
cancelled_error (void)
{
  return g_error_new_literal (G_IO_ERROR, G_IO_ERROR_CANCELLED, "Operation was cancelled");
}

static gboolean
task_cancelled (FpiDeviceElanmocLegacy *self)
{
  return g_cancellable_is_cancelled (fpi_device_get_cancellable (FP_DEVICE (self)));
}

static void
suspend_park (FpiDeviceElanmocLegacy *self)
{
  self->suspend_requested = FALSE;
  self->suspended = TRUE;
  fpi_device_suspend_complete (FP_DEVICE (self), NULL);
}

static gboolean
release_interface (FpiDeviceElanmocLegacy *self, GError **error)
{
  if (!self->claimed)
    return TRUE;

  self->claimed = FALSE;
  return g_usb_device_release_interface (fpi_device_get_usb_device (FP_DEVICE (self)), 0, 0, error);
}

static void
count_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  if (!error)
    elan_legacy_parse_count (reply, len, &self->count, &error);

  if (error)
    fpi_ssm_mark_failed (self->task_ssm, error);
  else
    fpi_ssm_next_state (self->task_ssm);
}

static void
drain_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  if (g_error_matches (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_TIMED_OUT) ||
      (!error && len == 0))
    {
      g_clear_error (&error);
      fpi_ssm_next_state (self->task_ssm);
      return;
    }

  if (error)
    {
      fpi_ssm_mark_failed (self->task_ssm, error);
      return;
    }

  fp_warn ("Discarding a stale %zu-byte scan reply (status 0x%02x)",
           len, len > 1 ? reply[1] : 0);

  if (++self->drained >= ELAN_LEGACY_DRAIN_MAX)
    {
      fpi_ssm_mark_failed (self->task_ssm,
                           fpi_device_error_new_msg (FP_DEVICE_ERROR_PROTO,
                                                     "Sensor keeps sending stale scan replies"));
      return;
    }

  exchange (self, NULL, EXCHANGE_DRAIN, ELAN_LEGACY_REPLY_MAX, drain_cb);
}

static void
start_drain (FpiDeviceElanmocLegacy *self)
{
  self->drained = 0;
  exchange (self, NULL, EXCHANGE_DRAIN, ELAN_LEGACY_REPLY_MAX, drain_cb);
}

/*
 * A scan read only ends when a finger is seen. To stop it the read is
 * cancelled and the sensor is told to abort, which has no reply.
 */
static void
scan_abort_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  if (self->suspend_requested && !task_cancelled (self))
    {
      if (error)
        {
          fp_warn ("Abort before suspend failed, the scan restarts on resume: %s",
                   error->message);
          g_error_free (error);
        }
      suspend_park (self);
      return;
    }

  /* The caller sees G_IO_ERROR_CANCELLED either way, so keep the failure visible. */
  if (error)
    {
      fp_warn ("Abort after cancellation failed: %s", error->message);
      g_error_free (error);
    }

  fpi_ssm_mark_failed (self->task_ssm,
                       cancelled_error ());
}

static void
start_scan (FpiDeviceElanmocLegacy *self,
            const ElanLegacyFrame  *frame,
            ReplyCallback           callback)
{
  if (task_cancelled (self))
    fpi_ssm_mark_failed (self->task_ssm, cancelled_error ());
  else
    exchange (self, frame, EXCHANGE_SCAN, 2, callback);
}

static gboolean
scan_interrupted (FpiDeviceElanmocLegacy *self, GError *error)
{
  if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    return FALSE;

  g_error_free (error);
  exchange_command (self, ELAN_LEGACY_OP_ABORT, 0, scan_abort_cb);
  return TRUE;
}

static gboolean
print_get_uid (FpPrint *print,
               guint8   uid[ELAN_LEGACY_UID_MAX],
               gsize   *uid_len,
               GError **error)
{
  g_autoptr(GVariant) data = NULL;
  g_autoptr(GVariant) uid_variant = NULL;
  const guint8 *stored;
  guint8 reserved0, reserved1;

  g_object_get (print, "fpi-data", &data, NULL);

  if (data && g_variant_check_format_string (data, "(yy@ay)", FALSE))
    {
      g_variant_get (data, "(yy@ay)", &reserved0, &reserved1, &uid_variant);
      stored = g_variant_get_fixed_array (uid_variant, uid_len, 1);

      if (reserved0 == 0 && reserved1 == 0 && elan_legacy_uid_valid (stored, *uid_len))
        {
          memcpy (uid, stored, *uid_len);
          return TRUE;
        }
    }

  g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID,
                       "Print does not belong to this driver");
  return FALSE;
}

static void
print_set_identity (FpPrint *print, const guint8 *uid, gsize uid_len)
{
  g_autofree gchar *user_id = g_strndup ((const gchar *) uid, uid_len);
  GVariant *uid_variant = g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, uid, uid_len, 1);

  fpi_print_set_type (print, FPI_PRINT_RAW);
  fpi_print_set_device_stored (print, TRUE);
  g_object_set (print,
                "fpi-data", g_variant_new ("(yy@ay)", 0, 0, uid_variant),
                "description", user_id,
                NULL);
  fpi_print_fill_from_user_id (print, user_id);
}

/* Completion of every action. */

static void
task_done (FpiSsm *ssm, FpDevice *device, GError *error)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  FpPrint *print = NULL;

  self->task_ssm = NULL;

  if (error)
    {
      fpi_device_action_error (device, error);
    }
  else
    {
      switch (fpi_device_get_current_action (device))
        {
        case FPI_DEVICE_ACTION_VERIFY:
          fpi_device_verify_complete (device, NULL);
          break;

        case FPI_DEVICE_ACTION_IDENTIFY:
          fpi_device_identify_complete (device, NULL);
          break;

        case FPI_DEVICE_ACTION_ENROLL:
          fpi_device_get_enroll_data (device, &print);
          fpi_device_enroll_complete (device, g_object_ref (print), NULL);
          break;

        case FPI_DEVICE_ACTION_DELETE:
          fpi_device_delete_complete (device, NULL);
          break;

        case FPI_DEVICE_ACTION_CLEAR_STORAGE:
          fpi_device_clear_storage_complete (device, NULL);
          break;

        case FPI_DEVICE_ACTION_NONE:
        case FPI_DEVICE_ACTION_PROBE:
        case FPI_DEVICE_ACTION_OPEN:
        case FPI_DEVICE_ACTION_CLOSE:
        case FPI_DEVICE_ACTION_CAPTURE:
        case FPI_DEVICE_ACTION_LIST:
          g_assert_not_reached ();
        }
    }

  /* A suspend that arrived after the last scan completes with the action. */
  if (self->suspend_requested)
    {
      self->suspend_requested = FALSE;
      fpi_device_suspend_complete (device, NULL);
    }
}

/*
 * Initialization: USB reset, a wait for the firmware, then the handshake.
 * It runs at open, and as a step of any action after an event that resets the
 * firmware's scan state: system resume and clearing the storage. The sensor
 * still answers commands then, but no longer reports a finger.
 */

static void
init_ready_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  gboolean ready = FALSE;

  if (!error)
    elan_legacy_parse_ready (reply, len, &ready, &error);

  if (error)
    {
      fpi_ssm_mark_failed (self->task_ssm, error);
      return;
    }

  if (ready)
    fpi_ssm_next_state (self->task_ssm);
  else if (++self->ready_tries < ELAN_LEGACY_READY_RETRIES)
    fpi_ssm_jump_to_state (self->task_ssm, INIT_READY);
  else
    fpi_ssm_mark_failed (self->task_ssm,
                         fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                   "Sensor did not become ready"));
}

static void
init_run_state (FpiSsm *ssm, FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  GUsbDevice *usb = fpi_device_get_usb_device (device);
  ElanLegacyFrame frame;
  GError *error = NULL;

  self->task_ssm = ssm;

  switch (fpi_ssm_get_cur_state (ssm))
    {
    case INIT_RESET:
      if (!release_interface (self, &error))
        {
          fp_dbg ("Releasing the interface before reset failed: %s", error->message);
          g_clear_error (&error);
        }
      if (!g_usb_device_reset (usb, &error))
        {
          fpi_ssm_mark_failed (ssm, error);
          break;
        }
      self->ready_tries = 0;
      fpi_ssm_next_state_delayed (ssm, ELAN_LEGACY_RESET_DELAY_MS);
      break;

    case INIT_CLAIM:
      if (!g_usb_device_claim_interface (usb, 0, 0, &error))
        {
          fpi_ssm_mark_failed (ssm, error);
          break;
        }
      self->claimed = TRUE;
      fpi_ssm_next_state (ssm);
      break;

    case INIT_READY:
      exchange_command (self, ELAN_LEGACY_OP_READY, 2, init_ready_cb);
      break;

    case INIT_MODE:
      elan_legacy_frame_mode (&frame);
      exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;

    case INIT_FIRMWARE:
      elan_legacy_frame_firmware (&frame);
      exchange_checked (self, &frame, 2, elan_legacy_parse_firmware);
      break;

    case INIT_DIMENSIONS:
      elan_legacy_frame_dimensions (&frame);
      exchange_checked (self, &frame, 4, elan_legacy_parse_dimensions);
      break;

    case INIT_COUNT:
      exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, count_cb);
      break;
    }
}

static void
start_init (FpiDeviceElanmocLegacy *self, FpiSsm *parent)
{
  fpi_ssm_start_subsm (parent, fpi_ssm_new (FP_DEVICE (self), init_run_state, INIT_NUM_STATES));
}

/* Open */

static void
open_done (FpiSsm *ssm, FpDevice *device, GError *error)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = NULL;
  if (error)
    release_interface (self, NULL);

  fpi_device_open_complete (device, error);
}

static void
elanmoc_legacy_open (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = fpi_ssm_new (device, init_run_state, INIT_NUM_STATES);
  fpi_ssm_start (self->task_ssm, open_done);
}

/* Close */

static void
close_abort_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  GError *release_error = NULL;

  release_interface (self, &release_error);
  if (error)
    g_clear_error (&release_error);
  else
    error = release_error;

  g_clear_object (&self->scan_cancellable);
  fpi_device_close_complete (FP_DEVICE (self), error);
}

static void
elanmoc_legacy_close (FpDevice *device)
{
  exchange_command (FPI_DEVICE_ELANMOC_LEGACY (device), ELAN_LEGACY_OP_ABORT, 0, close_abort_cb);
}

/* Verify and identify */

static void
report_match (FpiDeviceElanmocLegacy *self, FpPrint *scanned, GError *retry)
{
  FpDevice *device = FP_DEVICE (self);

  if (fpi_device_get_current_action (device) == FPI_DEVICE_ACTION_VERIFY)
    {
      FpPrint *enrolled = NULL;
      FpiMatchResult result = FPI_MATCH_FAIL;

      fpi_device_get_verify_data (device, &enrolled);
      if (retry)
        result = FPI_MATCH_ERROR;
      else if (scanned && fp_print_equal (enrolled, scanned))
        result = FPI_MATCH_SUCCESS;

      fpi_device_verify_report (device, result, scanned, retry);
    }
  else
    {
      GPtrArray *prints = NULL;
      FpPrint *match = NULL;
      guint index;

      fpi_device_get_identify_data (device, &prints);
      if (scanned && g_ptr_array_find_with_equal_func (prints, scanned,
                                                       (GEqualFunc) fp_print_equal, &index))
        match = g_ptr_array_index (prints, index);

      fpi_device_identify_report (device, match, scanned, retry);
    }
}

static void
identify_scan_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  ElanLegacyScanResult result;

  if (error && scan_interrupted (self, error))
    return;

  if (!error)
    elan_legacy_parse_scan (reply, len, &result, &self->slot, &error);

  if (error)
    {
      fpi_ssm_mark_failed (self->task_ssm, error);
      return;
    }

  fp_dbg ("Scan result 0x%02x", reply[1]);

  switch (result)
    {
    case ELAN_LEGACY_SCAN_MATCH:
      fpi_ssm_next_state (self->task_ssm);
      return;

    case ELAN_LEGACY_SCAN_NO_MATCH:
      report_match (self, NULL, NULL);
      break;

    case ELAN_LEGACY_SCAN_RETRY_CENTER:
      report_match (self, NULL, fpi_device_retry_new (FP_DEVICE_RETRY_CENTER_FINGER));
      break;

    case ELAN_LEGACY_SCAN_RETRY:
      report_match (self, NULL, fpi_device_retry_new (FP_DEVICE_RETRY_GENERAL));
      break;
    }

  fpi_ssm_mark_completed (self->task_ssm);
}

static void
identify_info_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  const guint8 *uid = NULL;
  gsize uid_len = 0;
  FpPrint *scanned = NULL;

  if (!error)
    elan_legacy_parse_info (reply, len, &uid, &uid_len, &error);

  if (error)
    {
      fpi_ssm_mark_failed (self->task_ssm, error);
      return;
    }

  if (uid)
    {
      scanned = fp_print_new (FP_DEVICE (self));
      print_set_identity (scanned, uid, uid_len);
    }
  else
    {
      fp_info ("Matched slot %u holds a record that libfprint did not create", self->slot);
    }

  report_match (self, scanned, NULL);
  fpi_ssm_mark_completed (self->task_ssm);
}

static void
identify_run_state (FpiSsm *ssm, FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  ElanLegacyFrame frame;

  self->task_ssm = ssm;

  switch (fpi_ssm_get_cur_state (ssm))
    {
    case IDENTIFY_INIT:
      if (!self->needs_init)
        {
          fpi_ssm_next_state (ssm);
          break;
        }
      self->needs_init = FALSE;
      start_init (self, ssm);
      break;

    case IDENTIFY_COUNT:
      if (task_cancelled (self))
        {
          fpi_ssm_mark_failed (ssm, cancelled_error ());
          break;
        }
      exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, count_cb);
      break;

    case IDENTIFY_MODE:
      if (self->count == 0)
        {
          report_match (self, NULL, NULL);
          fpi_ssm_mark_completed (ssm);
          break;
        }
      elan_legacy_frame_mode (&frame);
      exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;

    case IDENTIFY_DRAIN:
      start_drain (self);
      break;

    case IDENTIFY_SCAN:
      if (self->suspend_requested && !task_cancelled (self))
        {
          suspend_park (self);
          break;
        }
      elan_legacy_frame_command (&frame, ELAN_LEGACY_OP_IDENTIFY);
      start_scan (self, &frame, identify_scan_cb);
      break;

    case IDENTIFY_INFO:
      elan_legacy_frame_info (&frame, self->slot);
      exchange (self, &frame, EXCHANGE_COMMAND, ELAN_LEGACY_REPLY_MAX, identify_info_cb);
      break;
    }
}

static void
elanmoc_legacy_identify (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = fpi_ssm_new (device, identify_run_state, IDENTIFY_NUM_STATES);
  fpi_ssm_start (self->task_ssm, task_done);
}

/* Enroll */

static void
enroll_scan_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  gboolean accepted = FALSE;

  if (error && scan_interrupted (self, error))
    return;

  if (!error)
    elan_legacy_parse_enroll (reply, len, &accepted, &error);

  if (error)
    {
      fpi_ssm_mark_failed (self->task_ssm, error);
      return;
    }

  if (!accepted)
    {
      fpi_device_enroll_progress (FP_DEVICE (self), self->stage, NULL,
                                  fpi_device_retry_new (FP_DEVICE_RETRY_CENTER_FINGER));
      fpi_ssm_jump_to_state (self->task_ssm, ENROLL_SCAN);
      return;
    }

  self->stage++;
  fpi_device_enroll_progress (FP_DEVICE (self), self->stage, NULL, NULL);

  if (self->stage < ELAN_LEGACY_ENROLL_STAGES)
    fpi_ssm_jump_to_state (self->task_ssm, ENROLL_SCAN);
  else
    fpi_ssm_next_state (self->task_ssm);
}

static void
enroll_run_state (FpiSsm *ssm, FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  ElanLegacyFrame frame;
  GError *error = NULL;

  self->task_ssm = ssm;

  switch (fpi_ssm_get_cur_state (ssm))
    {
    case ENROLL_COUNT:
      exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, count_cb);
      break;

    case ENROLL_DRAIN:
      if (self->count >= ELAN_LEGACY_MAX_PRINTS)
        {
          fpi_ssm_mark_failed (ssm, fpi_device_error_new (FP_DEVICE_ERROR_DATA_FULL));
          break;
        }
      start_drain (self);
      break;

    case ENROLL_SCAN:
      elan_legacy_frame_enroll (&frame, self->count, self->stage);
      start_scan (self, &frame, enroll_scan_cb);
      break;

    case ENROLL_COMMIT:
      if (!elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_COMMIT,
                                       self->uid, self->uid_len, &error))
        {
          fpi_ssm_mark_failed (ssm, error);
          break;
        }
      exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;
    }
}

static void
elanmoc_legacy_enroll (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  g_autofree gchar *user_id = NULL;
  FpPrint *print = NULL;
  gsize user_id_len;

  fpi_device_get_enroll_data (device, &print);
  user_id = fpi_print_generate_user_id (print);
  user_id_len = strlen (user_id);

  if (!elan_legacy_uid_valid ((const guint8 *) user_id, user_id_len))
    {
      fpi_device_enroll_complete (device, NULL,
                                  fpi_device_error_new_msg (FP_DEVICE_ERROR_DATA_INVALID,
                                                            "Print identity does not fit the sensor"));
      return;
    }

  print_set_identity (print, (const guint8 *) user_id, user_id_len);
  memcpy (self->uid, user_id, user_id_len);
  self->uid_len = user_id_len;

  self->stage = 0;
  self->task_ssm = fpi_ssm_new (device, enroll_run_state, ENROLL_NUM_STATES);
  fpi_ssm_start (self->task_ssm, task_done);
}

/* Delete */

static void
delete_run_state (FpiSsm *ssm, FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  ElanLegacyFrame frame;
  GError *error = NULL;

  self->task_ssm = ssm;

  switch (fpi_ssm_get_cur_state (ssm))
    {
    case DELETE_COUNT_BEFORE:
    case DELETE_COUNT_AFTER:
      exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, count_cb);
      break;

    case DELETE_SEND:
      if (self->count == 0)
        {
          fpi_ssm_mark_failed (ssm, fpi_device_error_new (FP_DEVICE_ERROR_DATA_NOT_FOUND));
          break;
        }
      self->count_before = self->count;
      if (!elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_DELETE,
                                       self->uid, self->uid_len, &error))
        {
          fpi_ssm_mark_failed (ssm, error);
          break;
        }
      exchange_checked (self, &frame, 2, elan_legacy_parse_delete);
      break;

    case DELETE_CHECK:
      if (self->count + 1 != self->count_before)
        {
          fpi_ssm_mark_failed (ssm, fpi_device_error_new_msg (FP_DEVICE_ERROR_PROTO,
                                                              "Print count went from %u to %u on delete",
                                                              self->count_before, self->count));
          break;
        }
      fpi_ssm_mark_completed (ssm);
      break;
    }
}

static void
elanmoc_legacy_delete (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  FpPrint *print = NULL;
  GError *error = NULL;

  fpi_device_get_delete_data (device, &print);
  if (!print_get_uid (print, self->uid, &self->uid_len, &error))
    {
      fpi_device_delete_complete (device, error);
      return;
    }

  self->task_ssm = fpi_ssm_new (device, delete_run_state, DELETE_NUM_STATES);
  fpi_ssm_start (self->task_ssm, task_done);
}

/* Clear storage */

static void
clear_run_state (FpiSsm *ssm, FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  ElanLegacyFrame frame;

  self->task_ssm = ssm;

  switch (fpi_ssm_get_cur_state (ssm))
    {
    case CLEAR_SEND:
      elan_legacy_frame_command (&frame, ELAN_LEGACY_OP_CLEAR);
      exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;

    case CLEAR_INIT:
      start_init (self, ssm);
      break;

    case CLEAR_CHECK:
      if (self->count != 0)
        {
          fpi_ssm_mark_failed (ssm, fpi_device_error_new_msg (FP_DEVICE_ERROR_PROTO,
                                                              "%u prints remain after clearing the sensor",
                                                              self->count));
          break;
        }
      fpi_ssm_mark_completed (ssm);
      break;
    }
}

static void
elanmoc_legacy_clear_storage (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = fpi_ssm_new (device, clear_run_state, CLEAR_NUM_STATES);
  fpi_ssm_start (self->task_ssm, task_done);
}

/* Cancel, suspend and resume */

static void
elanmoc_legacy_cancel (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  if (self->scanning)
    g_cancellable_cancel (self->scan_cancellable);
}

/*
 * Verification survives suspend: the scan in progress is aborted, or the
 * state machine stops before its next scan. Resume initializes the sensor
 * again and starts over. Other actions are short or need a finger
 * throughout, so they are cancelled.
 */
static void
elanmoc_legacy_suspend (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);
  FpiDeviceAction action = fpi_device_get_current_action (device);

  if (action != FPI_DEVICE_ACTION_VERIFY && action != FPI_DEVICE_ACTION_IDENTIFY)
    {
      fpi_device_suspend_complete (device, fpi_device_error_new (FP_DEVICE_ERROR_NOT_SUPPORTED));
      return;
    }

  self->suspend_requested = TRUE;
  if (self->scanning)
    g_cancellable_cancel (self->scan_cancellable);
}

static void
elanmoc_legacy_resume (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  fpi_device_resume_complete (device, NULL);

  if (!self->suspended)
    return;

  self->suspended = FALSE;
  if (task_cancelled (self))
    {
      fpi_ssm_mark_failed (self->task_ssm, cancelled_error ());
      return;
    }

  self->needs_init = TRUE;
  fpi_ssm_jump_to_state (self->task_ssm, IDENTIFY_INIT);
}

/* Device */

static void
elanmoc_legacy_probe (FpDevice *device)
{
  fpi_device_probe_complete (device, NULL, NULL, NULL);
}

static void
fpi_device_elanmoc_legacy_dispose (GObject *object)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (object);

  g_clear_object (&self->scan_cancellable);

  G_OBJECT_CLASS (fpi_device_elanmoc_legacy_parent_class)->dispose (object);
}

static void
fpi_device_elanmoc_legacy_init (FpiDeviceElanmocLegacy *self)
{
}

static void
fpi_device_elanmoc_legacy_class_init (FpiDeviceElanmocLegacyClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  FpDeviceClass *dev_class = FP_DEVICE_CLASS (klass);

  object_class->dispose = fpi_device_elanmoc_legacy_dispose;

  dev_class->id = FP_COMPONENT;
  dev_class->full_name = "ELAN MOC Sensor (legacy protocol)";
  dev_class->type = FP_DEVICE_TYPE_USB;
  dev_class->scan_type = FP_SCAN_TYPE_PRESS;
  dev_class->id_table = id_table;
  dev_class->nr_enroll_stages = ELAN_LEGACY_ENROLL_STAGES;
  dev_class->temp_hot_seconds = -1;

  dev_class->probe = elanmoc_legacy_probe;
  dev_class->open = elanmoc_legacy_open;
  dev_class->close = elanmoc_legacy_close;
  dev_class->verify = elanmoc_legacy_identify;
  dev_class->identify = elanmoc_legacy_identify;
  dev_class->enroll = elanmoc_legacy_enroll;
  dev_class->delete = elanmoc_legacy_delete;
  dev_class->clear_storage = elanmoc_legacy_clear_storage;
  dev_class->cancel = elanmoc_legacy_cancel;
  dev_class->suspend = elanmoc_legacy_suspend;
  dev_class->resume = elanmoc_legacy_resume;

  fpi_device_class_auto_initialize_features (dev_class);
}
