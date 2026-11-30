/*
 * ELAN 04f3:0c5e driver: verify and identify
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

enum identify_states {
  IDENTIFY_INIT,
  IDENTIFY_COUNT,
  IDENTIFY_MODE,
  IDENTIFY_DRAIN,
  IDENTIFY_SCAN,
  IDENTIFY_INFO,
  IDENTIFY_NUM_STATES,
};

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

  if (error && legacy_scan_interrupted (self, error))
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

    case ELAN_LEGACY_SCAN_RETRY_REMOVE:
      report_match (self, NULL, fpi_device_retry_new (FP_DEVICE_RETRY_REMOVE_FINGER));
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
      legacy_print_set_identity (scanned, uid, uid_len);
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
      legacy_start_init (self, ssm);
      break;

    case IDENTIFY_COUNT:
      if (legacy_task_cancelled (self))
        {
          fpi_ssm_mark_failed (ssm, legacy_cancelled_error ());
          break;
        }
      legacy_exchange_command (self, ELAN_LEGACY_OP_COUNT, 2, legacy_count_cb);
      break;

    case IDENTIFY_MODE:
      if (self->count == 0)
        {
          report_match (self, NULL, NULL);
          fpi_ssm_mark_completed (ssm);
          break;
        }
      elan_legacy_frame_mode (&frame);
      legacy_exchange_checked (self, &frame, 2, elan_legacy_parse_ack);
      break;

    case IDENTIFY_DRAIN:
      legacy_start_drain (self);
      break;

    case IDENTIFY_SCAN:
      if (self->suspend_requested && !legacy_task_cancelled (self))
        {
          legacy_suspend_park (self);
          break;
        }
      elan_legacy_frame_command (&frame, ELAN_LEGACY_OP_IDENTIFY);
      legacy_start_scan (self, &frame, identify_scan_cb);
      break;

    case IDENTIFY_INFO:
      elan_legacy_frame_info (&frame, self->slot);
      legacy_exchange (self, &frame, EXCHANGE_COMMAND, ELAN_LEGACY_REPLY_MAX, identify_info_cb);
      break;
    }
}

void
elanmoc_legacy_identify (FpDevice *device)
{
  FpiDeviceElanmocLegacy *self = FPI_DEVICE_ELANMOC_LEGACY (device);

  self->task_ssm = fpi_ssm_new (device, identify_run_state, IDENTIFY_NUM_STATES);
  fpi_ssm_start (self->task_ssm, legacy_task_done);
}

void
legacy_identify_restart (FpiDeviceElanmocLegacy *self)
{
  self->needs_init = TRUE;
  fpi_ssm_jump_to_state (self->task_ssm, IDENTIFY_INIT);
}
