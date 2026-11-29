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
#include "elanmoc_legacy_private.h"

G_DEFINE_TYPE (FpiDeviceElanmocLegacy, fpi_device_elanmoc_legacy, FP_TYPE_DEVICE)

static const FpIdEntry id_table[] = {
  { .vid = 0x04f3, .pid = 0x0c5e, },
  { .vid = 0, .pid = 0, .driver_data = 0 },
};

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

void
legacy_task_done (FpiSsm *ssm, FpDevice *device, GError *error)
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
      if (!legacy_release_interface (self, &error))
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
      legacy_exchange_command (self, ELAN_LEGACY_OP_READY, 2, init_ready_cb);
      break;

    case INIT_MODE:
      elan_legacy_frame_mode (&frame);
      legacy_exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;

    case INIT_FIRMWARE:
      elan_legacy_frame_firmware (&frame);
      legacy_exchange_checked (self, &frame, 2, elan_legacy_parse_firmware);
      break;

    case INIT_DIMENSIONS:
      elan_legacy_frame_dimensions (&frame);
      legacy_exchange_checked (self, &frame, 4, elan_legacy_parse_dimensions);
      break;

    case INIT_COUNT:
      legacy_exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, legacy_count_cb);
      break;
    }
}

void
legacy_start_init (FpiDeviceElanmocLegacy *self, FpiSsm *parent)
{
  fpi_ssm_start_subsm (parent, fpi_ssm_new (FP_DEVICE (self), init_run_state, INIT_NUM_STATES));
}

static void
open_done (FpiSsm *ssm, FpDevice *device, GError *error)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = NULL;
  if (error)
    legacy_release_interface (self, NULL);

  fpi_device_open_complete (device, error);
}

static void
elanmoc_legacy_open (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = fpi_ssm_new (device, init_run_state, INIT_NUM_STATES);
  fpi_ssm_start (self->task_ssm, open_done);
}

static void
close_abort_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  GError *release_error = NULL;

  legacy_release_interface (self, &release_error);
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
  legacy_exchange_command (FPI_DEVICE_ELANMOC_LEGACY (device), ELAN_LEGACY_OP_ABORT, 0, close_abort_cb);
}

static void
elanmoc_legacy_cancel (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  if (self->scanning)
    g_cancellable_cancel (self->scan_cancellable);
}

/* Only a waiting verification is kept across suspend; it restarts on resume. */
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
  if (legacy_task_cancelled (self))
    {
      fpi_ssm_mark_failed (self->task_ssm, legacy_cancelled_error ());
      return;
    }

  legacy_identify_restart (self);
}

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
