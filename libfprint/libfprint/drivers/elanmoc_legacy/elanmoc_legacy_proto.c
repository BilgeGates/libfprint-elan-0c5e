/*
 * ELAN 04f3:0c5e (firmware 0x3014) match-on-chip protocol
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

#include <string.h>

#include "fp-device.h"
#include "fp-print.h"
#include "elanmoc_legacy_proto.h"

#define REPLY_OK 0x40
#define STATUS_READY 0x03
#define STATUS_DIRTY 0xfb
#define STATUS_NO_MATCH 0xfd
#define STATUS_NOT_FOUND 0xfe
#define STATUS_TOO_HIGH 0x41
#define STATUS_TOO_RIGHT 0x44

/* Identity frame: header, four zero bytes, UID length, UID, zero padding. */
#define IDENTITY_HEADER 3
#define IDENTITY_LEN_OFFSET 7
#define IDENTITY_UID_OFFSET 8

/* INFO reply: 40 00, then the identity body as committed. */
#define INFO_LEN_OFFSET 6
#define INFO_UID_OFFSET 7

G_STATIC_ASSERT (INFO_UID_OFFSET + ELAN_LEGACY_UID_MAX <= ELAN_LEGACY_INFO_SHORT);
G_STATIC_ASSERT (IDENTITY_UID_OFFSET + ELAN_LEGACY_UID_MAX <= ELAN_LEGACY_FRAME_MAX);

static gboolean
all_bytes (const guint8 *data, gsize len, guint8 value)
{
  gsize i;

  for (i = 0; i < len; i++)
    if (data[i] != value)
      return FALSE;
  return TRUE;
}

static gboolean
check_reply (const guint8 *reply, gsize len, gsize expected, GError **error)
{
  if (len != expected || reply[0] != REPLY_OK)
    {
      g_set_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                   "Unexpected reply (%zu bytes, first byte 0x%02x)",
                   len, len > 0 ? reply[0] : 0);
      return FALSE;
    }
  return TRUE;
}

static void
frame_set (ElanLegacyFrame *frame, const guint8 *bytes, gsize len)
{
  memset (frame, 0, sizeof (*frame));
  memcpy (frame->data, bytes, len);
  frame->len = len;
}

void
elan_legacy_frame_command (ElanLegacyFrame *frame, ElanLegacyOp op)
{
  const guint8 bytes[] = { 0x40, 0xff, (guint8) op };

  frame_set (frame, bytes, sizeof (bytes));
}

void
elan_legacy_frame_firmware (ElanLegacyFrame *frame)
{
  const guint8 bytes[] = { 0x40, 0x19 };

  frame_set (frame, bytes, sizeof (bytes));
}

void
elan_legacy_frame_dimensions (ElanLegacyFrame *frame)
{
  const guint8 bytes[] = { 0x00, 0x0c };

  frame_set (frame, bytes, sizeof (bytes));
}

void
elan_legacy_frame_mode (ElanLegacyFrame *frame, guint8 mode)
{
  const guint8 bytes[] = { 0x40, 0xff, ELAN_LEGACY_OP_MODE, mode };

  frame_set (frame, bytes, sizeof (bytes));
}

void
elan_legacy_frame_info (ElanLegacyFrame *frame, guint slot)
{
  const guint8 bytes[] = { 0x40, 0xff, ELAN_LEGACY_OP_INFO, (guint8) slot };

  g_return_if_fail (slot < ELAN_LEGACY_MAX_PRINTS);
  frame_set (frame, bytes, sizeof (bytes));
}

/* The firmware picks a free slot itself; byte 3 carries the active count. */
void
elan_legacy_frame_enroll (ElanLegacyFrame *frame, guint count, guint stage)
{
  const guint8 bytes[] = {
    0x40, 0xff, ELAN_LEGACY_OP_ENROLL, (guint8) count, ELAN_LEGACY_ENROLL_STAGES, (guint8) stage, 0x00
  };

  g_return_if_fail (count < ELAN_LEGACY_MAX_PRINTS);
  g_return_if_fail (stage < ELAN_LEGACY_ENROLL_STAGES);
  frame_set (frame, bytes, sizeof (bytes));
}

gboolean
elan_legacy_frame_identity (ElanLegacyFrame *frame,
                            ElanLegacyOp     op,
                            const guint8    *uid,
                            gsize            uid_len,
                            GError         **error)
{
  const guint8 header[] = { 0x40, 0xff, (guint8) op };

  g_return_val_if_fail (op == ELAN_LEGACY_OP_COMMIT || op == ELAN_LEGACY_OP_DELETE, FALSE);

  if (!elan_legacy_uid_valid (uid, uid_len))
    {
      g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID,
                           "Print identity is not a valid libfprint identity");
      return FALSE;
    }

  frame_set (frame, header, sizeof (header));
  frame->data[IDENTITY_LEN_OFFSET] = (guint8) uid_len;
  memcpy (frame->data + IDENTITY_UID_OFFSET, uid, uid_len);
  frame->len = ELAN_LEGACY_FRAME_MAX;

  return TRUE;
}

/* FP1-YYYYMMDD-F-XXXXXXXX-user, as produced by fpi_print_generate_user_id(). */
gboolean
elan_legacy_uid_valid (const guint8 *uid, gsize uid_len)
{
  guint date = 0;
  gint finger;
  gsize i;

  if (uid == NULL || uid_len < ELAN_LEGACY_UID_MIN || uid_len > ELAN_LEGACY_UID_MAX)
    return FALSE;
  if (memcmp (uid, "FP1-", 4) != 0 || memchr (uid, '\0', uid_len) != NULL)
    return FALSE;
  if (!g_utf8_validate ((const gchar *) uid, uid_len, NULL))
    return FALSE;
  if (uid[12] != '-' || uid[14] != '-' || uid[23] != '-')
    return FALSE;

  for (i = 4; i < 12; i++)
    {
      if (!g_ascii_isdigit (uid[i]))
        return FALSE;
      date = date * 10 + (uid[i] - '0');
    }
  for (i = 15; i < 23; i++)
    if (!g_ascii_isxdigit (uid[i]))
      return FALSE;

  /* FP_FINGER_UNKNOWN is valid: clients do not have to set the finger. */
  finger = g_ascii_xdigit_value (uid[13]);
  if (finger < FP_FINGER_UNKNOWN || finger > FP_FINGER_LAST)
    return FALSE;

  return date == 0 || g_date_valid_dmy ((GDateDay) (date % 100),
                                        (GDateMonth) ((date / 100) % 100),
                                        (GDateYear) (date / 10000));
}

gboolean
elan_legacy_parse_ready (const guint8 *reply, gsize len, gboolean *ready, GError **error)
{
  if (!check_reply (reply, len, 2, error))
    return FALSE;

  *ready = reply[1] == STATUS_READY;
  return TRUE;
}

gboolean
elan_legacy_parse_ack (const guint8 *reply, gsize len, GError **error)
{
  if (!check_reply (reply, len, 2, error))
    return FALSE;

  if (reply[1] != 0x00)
    {
      g_set_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                   "Command refused with status 0x%02x", reply[1]);
      return FALSE;
    }
  return TRUE;
}

/* MODE differs between firmware versions, so unlisted ones are refused. */
static const ElanLegacyFirmware firmwares[] = {
  { .version = 0x0302, .mode = 0x00 },
  { .version = 0x3014, .mode = 0x03 },
};

const ElanLegacyFirmware *
elan_legacy_firmware_lookup (guint16 version)
{
  for (gsize i = 0; i < G_N_ELEMENTS (firmwares); i++)
    if (firmwares[i].version == version)
      return &firmwares[i];
  return NULL;
}

/* The firmware reply is the only one without the 0x40 prefix. */
gboolean
elan_legacy_parse_firmware (const guint8 *reply, gsize len, guint16 *version, GError **error)
{
  if (len != 2)
    {
      g_set_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                   "Unexpected firmware reply (%zu bytes)", len);
      return FALSE;
    }

  *version = (reply[0] << 8) | reply[1];
  return TRUE;
}

gboolean
elan_legacy_parse_dimensions (const guint8 *reply, gsize len, GError **error)
{
  const guint8 expected[] = { ELAN_LEGACY_SENSOR_SIZE, 0x00, ELAN_LEGACY_SENSOR_SIZE, 0x00 };

  if (len != sizeof (expected) || memcmp (reply, expected, sizeof (expected)) != 0)
    {
      g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_NOT_SUPPORTED,
                           "Sensor dimensions are not supported");
      return FALSE;
    }
  return TRUE;
}

gboolean
elan_legacy_parse_count (const guint8 *reply, gsize len, guint *count, GError **error)
{
  if (!check_reply (reply, len, 2, error))
    return FALSE;

  if (reply[1] > ELAN_LEGACY_MAX_PRINTS)
    {
      g_set_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                   "Invalid enrolled print count %u", reply[1]);
      return FALSE;
    }

  *count = reply[1];
  return TRUE;
}

gboolean
elan_legacy_parse_scan (const guint8         *reply,
                        gsize                 len,
                        ElanLegacyScanResult *result,
                        guint                *slot,
                        GError              **error)
{
  if (!check_reply (reply, len, 2, error))
    return FALSE;

  *slot = 0;
  if (reply[1] < ELAN_LEGACY_MAX_PRINTS)
    {
      *result = ELAN_LEGACY_SCAN_MATCH;
      *slot = reply[1];
    }
  else if (reply[1] == STATUS_NO_MATCH)
    {
      *result = ELAN_LEGACY_SCAN_NO_MATCH;
    }
  else if (reply[1] == STATUS_DIRTY)
    {
      *result = ELAN_LEGACY_SCAN_RETRY_REMOVE;
    }
  else if (reply[1] >= STATUS_TOO_HIGH && reply[1] <= STATUS_TOO_RIGHT)
    {
      *result = ELAN_LEGACY_SCAN_RETRY_CENTER;
    }
  else
    {
      *result = ELAN_LEGACY_SCAN_RETRY;
    }
  return TRUE;
}

gboolean
elan_legacy_parse_enroll (const guint8 *reply, gsize len, gboolean *accepted, GError **error)
{
  if (!check_reply (reply, len, 2, error))
    return FALSE;

  *accepted = reply[1] == 0x00;
  return TRUE;
}

gboolean
elan_legacy_parse_delete (const guint8 *reply, gsize len, GError **error)
{
  if (!check_reply (reply, len, 2, error))
    return FALSE;

  if (reply[1] == STATUS_NOT_FOUND)
    {
      g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_NOT_FOUND,
                           "Print is not stored on the sensor");
      return FALSE;
    }
  if (reply[1] != 0x00)
    {
      g_set_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                   "Delete refused with status 0x%02x", reply[1]);
      return FALSE;
    }
  return TRUE;
}

/* *uid is NULL for a record this driver did not write, e.g. by Windows. */
gboolean
elan_legacy_parse_info (const guint8  *reply,
                        gsize          len,
                        const guint8 **uid,
                        gsize         *uid_len,
                        GError       **error)
{
  const guint8 zeros[4] = { 0 };
  gsize length;

  *uid = NULL;
  *uid_len = 0;

  if ((len != ELAN_LEGACY_INFO_SHORT && len != ELAN_LEGACY_REPLY_MAX) ||
      reply[0] != REPLY_OK || reply[1] != 0x00)
    {
      g_set_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                   "Unexpected print info reply (%zu bytes)", len);
      return FALSE;
    }

  if (all_bytes (reply + 2, len - 2, 0x00) || all_bytes (reply + 2, len - 2, 0xff))
    {
      g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                           "Matched slot holds no print identity");
      return FALSE;
    }

  if (memcmp (reply + 2, zeros, sizeof (zeros)) != 0 ||
      memcmp (reply + INFO_UID_OFFSET, "FP1-", 4) != 0)
    return TRUE;

  length = reply[INFO_LEN_OFFSET];
  if (!elan_legacy_uid_valid (reply + INFO_UID_OFFSET, length))
    {
      g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO,
                           "Malformed libfprint identity in print info");
      return FALSE;
    }

  *uid = reply + INFO_UID_OFFSET;
  *uid_len = length;
  return TRUE;
}
