/*
 * libFuzzer target for the elanmoc_legacy protocol parsers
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

/* Besides memory errors, the target aborts when a parser breaks its contract. */

#include <stdlib.h>
#include <string.h>

#include "drivers/elanmoc_legacy/elanmoc_legacy_proto.h"

#define CHECK(cond) do { if (!(cond)) abort (); } while (0)

/* A parser either succeeds without an error or fails with exactly one. */
static void
check_result (gboolean ok, GError **error)
{
  CHECK (ok == (*error == NULL));
  g_clear_error (error);
}

static void
check_identity (const guint8 *uid, gsize len)
{
  ElanLegacyFrame frame;
  guint8 info[ELAN_LEGACY_REPLY_MAX];
  const guint8 *parsed;
  gsize parsed_len;
  GError *error = NULL;
  gboolean valid = elan_legacy_uid_valid (uid, len);
  gboolean ok;

  ok = elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_COMMIT, uid, len, &error);
  CHECK (ok == valid);
  check_result (ok, &error);
  if (!ok)
    return;

  CHECK (len >= ELAN_LEGACY_UID_MIN && len <= ELAN_LEGACY_UID_MAX);
  CHECK (frame.len == ELAN_LEGACY_FRAME_MAX);

  /* What is committed must read back unchanged from a 71-byte INFO reply. */
  info[0] = 0x40;
  info[1] = 0x00;
  memcpy (info + 2, frame.data + 3, sizeof (info) - 2);
  ok = elan_legacy_parse_info (info, sizeof (info), &parsed, &parsed_len, &error);
  CHECK (ok);
  check_result (ok, &error);
  CHECK (parsed != NULL && parsed_len == len && memcmp (parsed, uid, len) == 0);
}

static void
check_replies (const guint8 *reply, gsize len)
{
  ElanLegacyScanResult result;
  const guint8 *uid;
  gboolean flag = FALSE, ok;
  GError *error = NULL;
  gsize uid_len;
  const ElanLegacyFirmware *firmware;
  guint value;
  guint16 version;

  ok = elan_legacy_parse_ready (reply, len, &flag, &error);
  check_result (ok, &error);
  ok = elan_legacy_parse_ack (reply, len, &error);
  check_result (ok, &error);
  version = 0;
  ok = elan_legacy_parse_firmware (reply, len, &version, &error);
  check_result (ok, &error);
  CHECK (!ok || version == ((reply[0] << 8) | reply[1]));
  firmware = elan_legacy_firmware_lookup (version);
  CHECK (firmware == NULL || firmware->version == version);
  ok = elan_legacy_parse_dimensions (reply, len, &error);
  check_result (ok, &error);

  value = G_MAXUINT;
  ok = elan_legacy_parse_count (reply, len, &value, &error);
  check_result (ok, &error);
  CHECK (!ok || value <= ELAN_LEGACY_MAX_PRINTS);

  value = G_MAXUINT;
  ok = elan_legacy_parse_scan (reply, len, &result, &value, &error);
  check_result (ok, &error);
  CHECK (!ok || result != ELAN_LEGACY_SCAN_MATCH || value < ELAN_LEGACY_MAX_PRINTS);

  ok = elan_legacy_parse_enroll (reply, len, &flag, &error);
  check_result (ok, &error);
  ok = elan_legacy_parse_delete (reply, len, &error);
  check_result (ok, &error);

  ok = elan_legacy_parse_info (reply, len, &uid, &uid_len, &error);
  check_result (ok, &error);
  if (ok && uid)
    {
      CHECK (uid >= reply && uid + uid_len <= reply + len);
      CHECK (elan_legacy_uid_valid (uid, uid_len));
    }
  if (!ok)
    CHECK (uid == NULL && uid_len == 0);
}

int LLVMFuzzerTestOneInput (const guint8 *data,
                            size_t        size);

int
LLVMFuzzerTestOneInput (const guint8 *data, size_t size)
{
  /* An exact-size copy, so that any read past the end is reported. */
  guint8 *copy = malloc (size ? size : 1);

  CHECK (copy != NULL);
  memcpy (copy, data, size);

  check_replies (copy, size);
  check_identity (copy, size);

  free (copy);
  return 0;
}
