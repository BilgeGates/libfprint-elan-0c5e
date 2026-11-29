/*
 * ELAN 04f3:0c5e driver: enroll, delete and clear storage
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

void
legacy_print_set_identity (FpPrint *print, const guint8 *uid, gsize uid_len)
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

static void
enroll_scan_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  gboolean accepted = FALSE;

  if (error && legacy_scan_interrupted (self, error))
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
      legacy_exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, legacy_count_cb);
      break;

    case ENROLL_DRAIN:
      if (self->count >= ELAN_LEGACY_MAX_PRINTS)
        {
          fpi_ssm_mark_failed (ssm, fpi_device_error_new (FP_DEVICE_ERROR_DATA_FULL));
          break;
        }
      legacy_start_drain (self);
      break;

    case ENROLL_SCAN:
      elan_legacy_frame_enroll (&frame, self->count, self->stage);
      legacy_start_scan (self, &frame, enroll_scan_cb);
      break;

    case ENROLL_COMMIT:
      if (!elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_COMMIT,
                                       self->uid, self->uid_len, &error))
        {
          fpi_ssm_mark_failed (ssm, error);
          break;
        }
      legacy_exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;
    }
}

void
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

  legacy_print_set_identity (print, (const guint8 *) user_id, user_id_len);
  memcpy (self->uid, user_id, user_id_len);
  self->uid_len = user_id_len;

  self->stage = 0;
  self->task_ssm = fpi_ssm_new (device, enroll_run_state, ENROLL_NUM_STATES);
  fpi_ssm_start (self->task_ssm, legacy_task_done);
}

/* A print the sensor does not hold is already deleted, as in other drivers. */
static void
delete_ack_cb (FpiDeviceElanmocLegacy *self, const guint8 *reply, gsize len, GError *error)
{
  if (!error)
    elan_legacy_parse_delete (reply, len, &error);

  if (g_error_matches (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_NOT_FOUND))
    {
      fp_info ("Print is not stored on the sensor, nothing to delete");
      g_error_free (error);
      fpi_ssm_mark_completed (self->task_ssm);
      return;
    }

  if (error)
    fpi_ssm_mark_failed (self->task_ssm, error);
  else
    fpi_ssm_next_state (self->task_ssm);
}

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
      legacy_exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, legacy_count_cb);
      break;

    case DELETE_SEND:
      if (self->count == 0)
        {
          fp_info ("Sensor holds no prints, nothing to delete");
          fpi_ssm_mark_completed (ssm);
          break;
        }
      self->count_before = self->count;
      if (!elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_DELETE,
                                       self->uid, self->uid_len, &error))
        {
          fpi_ssm_mark_failed (ssm, error);
          break;
        }
      legacy_exchange (self, &frame, EXCHANGE_COMMAND, 2, delete_ack_cb);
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

void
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
  fpi_ssm_start (self->task_ssm, legacy_task_done);
}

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
      legacy_exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;

    case CLEAR_INIT:
      legacy_start_init (self, ssm);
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

void
elanmoc_legacy_clear_storage (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = fpi_ssm_new (device, clear_run_state, CLEAR_NUM_STATES);
  fpi_ssm_start (self->task_ssm, legacy_task_done);
}
