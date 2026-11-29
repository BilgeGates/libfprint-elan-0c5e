/*
 * ELAN 04f3:0c5e driver: USB exchanges and scans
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
#include "elanmoc_legacy_private.h"

typedef struct
{
  ExchangeKind  kind;
  gsize         reply_len;
  ReplyCallback callback;
  ReplyCheck    check;
  guint         empty_reads;
} Exchange;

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
    {
      self->scanning = FALSE;
      fpi_device_report_finger_status (FP_DEVICE (self),
                                       error ? FP_FINGER_STATUS_NONE : FP_FINGER_STATUS_PRESENT);
    }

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

void
legacy_exchange (FpiDeviceElanmocLegacy *self,
                 const ElanLegacyFrame  *frame,
                 ExchangeKind            kind,
                 gsize                   reply_len,
                 ReplyCallback           callback)
{
  exchange_full (self, frame, kind, reply_len, callback, NULL);
}

void
legacy_exchange_checked (FpiDeviceElanmocLegacy *self,
                         const ElanLegacyFrame  *frame,
                         gsize                   reply_len,
                         ReplyCheck              check)
{
  exchange_full (self, frame, EXCHANGE_COMMAND, reply_len, NULL, check);
}

void
legacy_exchange_command (FpiDeviceElanmocLegacy *self,
                         ElanLegacyOp            op,
                         gsize                   reply_len,
                         ReplyCallback           callback)
{
  ElanLegacyFrame frame;

  elan_legacy_frame_command (&frame, op);
  legacy_exchange (self, &frame, EXCHANGE_COMMAND, reply_len, callback);
}

GError *
legacy_cancelled_error (void)
{
  return g_error_new_literal (G_IO_ERROR, G_IO_ERROR_CANCELLED, "Operation was cancelled");
}

gboolean
legacy_task_cancelled (FpiDeviceElanmocLegacy *self)
{
  return g_cancellable_is_cancelled (fpi_device_get_cancellable (FP_DEVICE (self)));
}

void
legacy_suspend_park (FpiDeviceElanmocLegacy *self)
{
  self->suspend_requested = FALSE;
  self->suspended = TRUE;
  fpi_device_suspend_complete (FP_DEVICE (self), NULL);
}

gboolean
legacy_release_interface (FpiDeviceElanmocLegacy *self, GError **error)
{
  if (!self->claimed)
    return TRUE;

  self->claimed = FALSE;
  return g_usb_device_release_interface (fpi_device_get_usb_device (FP_DEVICE (self)), 0, 0, error);
}

void
legacy_count_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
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

  legacy_exchange (self, NULL, EXCHANGE_DRAIN, ELAN_LEGACY_REPLY_MAX, drain_cb);
}

void
legacy_start_drain (FpiDeviceElanmocLegacy *self)
{
  self->drained = 0;
  legacy_exchange (self, NULL, EXCHANGE_DRAIN, ELAN_LEGACY_REPLY_MAX, drain_cb);
}

/* A scan only ends on a finger: cancel the read, then send ABORT (no reply). */
static void
scan_abort_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  if (self->suspend_requested && !legacy_task_cancelled (self))
    {
      if (error)
        {
          fp_warn ("Abort before suspend failed, the scan restarts on resume: %s",
                   error->message);
          g_error_free (error);
        }
      legacy_suspend_park (self);
      return;
    }

  if (error)
    {
      fp_warn ("Abort after cancellation failed: %s", error->message);
      g_error_free (error);
    }

  fpi_ssm_mark_failed (self->task_ssm,
                       legacy_cancelled_error ());
}

void
legacy_start_scan (FpiDeviceElanmocLegacy *self,
                   const ElanLegacyFrame  *frame,
                   ReplyCallback           callback)
{
  if (legacy_task_cancelled (self))
    {
      fpi_ssm_mark_failed (self->task_ssm, legacy_cancelled_error ());
      return;
    }

  fpi_device_report_finger_status (FP_DEVICE (self), FP_FINGER_STATUS_NEEDED);
  legacy_exchange (self, frame, EXCHANGE_SCAN, 2, callback);
}

gboolean
legacy_scan_interrupted (FpiDeviceElanmocLegacy *self, GError *error)
{
  if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    return FALSE;

  g_error_free (error);
  legacy_exchange_command (self, ELAN_LEGACY_OP_ABORT, 0, scan_abort_cb);
  return TRUE;
}
