/*
 * Tests for the ELAN 04f3:0c5e protocol helpers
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
#include "drivers/elanmoc_legacy/elanmoc_legacy_proto.h"

#define UID "FP1-20261128-2-1A2B3C4D-tester"
#define UID_LEN (sizeof (UID) - 1)

static void
assert_frame (const ElanLegacyFrame *frame, const guint8 *expected, gsize len)
{
  g_assert_cmpmem (frame->data, frame->len, expected, len);
}

static gsize
info_reply (guint8 reply[ELAN_LEGACY_REPLY_MAX], const char *uid, gsize reply_len)
{
  gsize uid_len = strlen (uid);

  memset (reply, 0, ELAN_LEGACY_REPLY_MAX);
  reply[0] = 0x40;
  reply[6] = uid_len;
  memcpy (reply + 7, uid, uid_len);
  return reply_len;
}

static void
test_frames (void)
{
  ElanLegacyFrame frame;
  const guint8 count[] = { 0x40, 0xff, 0x04 };
  const guint8 clear[] = { 0x40, 0xff, 0x98 };
  const guint8 firmware[] = { 0x40, 0x19 };
  const guint8 dimensions[] = { 0x00, 0x0c };
  const guint8 mode[] = { 0x40, 0xff, 0x14, 0x03 }, mode_zero[] = { 0x40, 0xff, 0x14, 0x00 };
  const guint8 info[] = { 0x40, 0xff, 0x12, 0x09 };
  const guint8 enroll[] = { 0x40, 0xff, 0x01, 0x02, 0x09, 0x08, 0x00 };

  elan_legacy_frame_command (&frame, ELAN_LEGACY_OP_COUNT);
  assert_frame (&frame, count, sizeof (count));
  elan_legacy_frame_command (&frame, ELAN_LEGACY_OP_CLEAR);
  assert_frame (&frame, clear, sizeof (clear));
  elan_legacy_frame_firmware (&frame);
  assert_frame (&frame, firmware, sizeof (firmware));
  elan_legacy_frame_dimensions (&frame);
  assert_frame (&frame, dimensions, sizeof (dimensions));
  elan_legacy_frame_mode (&frame, 0x03);
  assert_frame (&frame, mode, sizeof (mode));
  elan_legacy_frame_mode (&frame, 0x00);
  assert_frame (&frame, mode_zero, sizeof (mode_zero));
  elan_legacy_frame_info (&frame, 9);
  assert_frame (&frame, info, sizeof (info));
  elan_legacy_frame_enroll (&frame, 2, 8);
  assert_frame (&frame, enroll, sizeof (enroll));
}

static void
test_frame_identity (void)
{
  g_autoptr(GError) error = NULL;
  ElanLegacyFrame frame;
  guint8 expected[ELAN_LEGACY_FRAME_MAX] = { 0x40, 0xff, 0x13 };

  expected[7] = UID_LEN;
  memcpy (expected + 8, UID, UID_LEN);

  g_assert_true (elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_DELETE,
                                             (const guint8 *) UID, UID_LEN, &error));
  g_assert_no_error (error);
  assert_frame (&frame, expected, sizeof (expected));

  expected[2] = 0x11;
  g_assert_true (elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_COMMIT,
                                             (const guint8 *) UID, UID_LEN, &error));
  assert_frame (&frame, expected, sizeof (expected));

  g_assert_false (elan_legacy_frame_identity (&frame, ELAN_LEGACY_OP_COMMIT,
                                              (const guint8 *) "FP1-x", 5, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID);
}

static void
test_frame_bounds (void)
{
  ElanLegacyFrame frame = { 0 };

  g_test_expect_message (G_LOG_DOMAIN, G_LOG_LEVEL_CRITICAL, "*slot < ELAN_LEGACY_MAX_PRINTS*");
  elan_legacy_frame_info (&frame, ELAN_LEGACY_MAX_PRINTS);
  g_test_assert_expected_messages ();

  g_test_expect_message (G_LOG_DOMAIN, G_LOG_LEVEL_CRITICAL, "*stage < ELAN_LEGACY_ENROLL_STAGES*");
  elan_legacy_frame_enroll (&frame, 0, ELAN_LEGACY_ENROLL_STAGES);
  g_test_assert_expected_messages ();

  g_assert_cmpuint (frame.len, ==, 0);
}

static void
test_uid (void)
{
  const char *valid[] = {
    UID,
    "FP1-00000000-1-00000000-",
    "FP1-20240229-A-abcdef01-x",
    "FP1-20261128-2-1A2B3C4D-123456789012345678901234567890123",
    "FP1-00000000-0-00000000-nobody",                             /* no metadata */
  };
  const char *invalid[] = {
    "FP1-20261128-2-1A2B3C4D",                                    /* too short */
    "FP1-20261128-2-1A2B3C4D-1234567890123456789012345678901234", /* too long */
    "FP2-20261128-2-1A2B3C4D-tester",
    "FP1-20261328-2-1A2B3C4D-tester",                             /* month 13 */
    "FP1-20230229-2-1A2B3C4D-tester",                             /* not a leap year */
    "FP1-2026112x-2-1A2B3C4D-tester",
    "FP1-20261128-B-1A2B3C4D-tester",                             /* finger 11 */
    "FP1-20261128-2-1A2B3C4G-tester",
    "FP1-20261128_2-1A2B3C4D-tester",
    "FP1-20261128-2_1A2B3C4D-tester",
    "FP1-20261128-2-1A2B3C4D_tester",
  };
  const guint8 nul_uid[] = "FP1-20261128-2-1A2B3C4D-te\0ster";
  const guint8 bad_utf8[] = "FP1-20261128-2-1A2B3C4D-te\xffster";
  gsize i;

  for (i = 0; i < G_N_ELEMENTS (valid); i++)
    g_assert_true (elan_legacy_uid_valid ((const guint8 *) valid[i], strlen (valid[i])));
  for (i = 0; i < G_N_ELEMENTS (invalid); i++)
    g_assert_false (elan_legacy_uid_valid ((const guint8 *) invalid[i], strlen (invalid[i])));

  g_assert_false (elan_legacy_uid_valid (nul_uid, sizeof (nul_uid) - 1));
  g_assert_false (elan_legacy_uid_valid (bad_utf8, sizeof (bad_utf8) - 1));
  g_assert_false (elan_legacy_uid_valid (NULL, UID_LEN));
}

static void
test_parse_simple (void)
{
  g_autoptr(GError) error = NULL;
  const guint8 ready[] = { 0x40, 0x03 }, busy[] = { 0x40, 0x00 };
  const guint8 ack[] = { 0x40, 0x00 }, nak[] = { 0x40, 0x01 }, no_prefix[] = { 0x41, 0x00 };
  const guint8 firmware[] = { 0x30, 0x14 }, firmware_0302[] = { 0x03, 0x02 };
  const guint8 dimensions[] = { 0x4f, 0x00, 0x4f, 0x00 }, dimensions_bad[] = { 0x4f, 0x00, 0x50, 0x00 };
  const guint8 count[] = { 0x40, 0x0a }, count_bad[] = { 0x40, 0x0b };
  gboolean flag = FALSE;
  guint value = 99;
  guint16 version;

  g_assert_true (elan_legacy_parse_ready (ready, 2, &flag, &error));
  g_assert_true (flag);
  g_assert_true (elan_legacy_parse_ready (busy, 2, &flag, &error));
  g_assert_false (flag);
  g_assert_false (elan_legacy_parse_ready (ready, 1, &flag, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  g_assert_true (elan_legacy_parse_ack (ack, 2, &error));
  g_assert_false (elan_legacy_parse_ack (nak, 2, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);
  g_assert_false (elan_legacy_parse_ack (no_prefix, 2, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);
  g_assert_false (elan_legacy_parse_ack (ack, 0, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  g_assert_true (elan_legacy_parse_firmware (firmware, 2, &version, &error));
  g_assert_no_error (error);
  g_assert_cmphex (version, ==, 0x3014);
  g_assert_true (elan_legacy_parse_firmware (firmware_0302, 2, &version, &error));
  g_assert_cmphex (version, ==, 0x0302);
  version = 0xaaaa;
  g_assert_false (elan_legacy_parse_firmware (firmware, 3, &version, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);
  g_assert_false (elan_legacy_parse_firmware (firmware, 1, &version, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);
  g_assert_cmphex (version, ==, 0xaaaa);

  g_assert_true (elan_legacy_parse_dimensions (dimensions, 4, &error));
  g_assert_false (elan_legacy_parse_dimensions (dimensions_bad, 4, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_NOT_SUPPORTED);
  g_clear_error (&error);
  g_assert_false (elan_legacy_parse_dimensions (dimensions, 3, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_NOT_SUPPORTED);
  g_clear_error (&error);

  g_assert_true (elan_legacy_parse_count (count, 2, &value, &error));
  g_assert_cmpuint (value, ==, 10);
  value = 99;
  g_assert_false (elan_legacy_parse_count (count_bad, 2, &value, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_assert_cmpuint (value, ==, 99);
}

static void
test_firmware_lookup (void)
{
  const ElanLegacyFirmware *firmware;

  firmware = elan_legacy_firmware_lookup (0x3014);
  g_assert_nonnull (firmware);
  g_assert_cmphex (firmware->version, ==, 0x3014);
  g_assert_cmphex (firmware->mode, ==, 0x03);

  firmware = elan_legacy_firmware_lookup (0x0302);
  g_assert_nonnull (firmware);
  g_assert_cmphex (firmware->version, ==, 0x0302);
  g_assert_cmphex (firmware->mode, ==, 0x00);

  g_assert_null (elan_legacy_firmware_lookup (0x3015));
  g_assert_null (elan_legacy_firmware_lookup (0x1430));
  g_assert_null (elan_legacy_firmware_lookup (0x0000));
  g_assert_null (elan_legacy_firmware_lookup (0xffff));
}

static void
test_parse_scan (void)
{
  g_autoptr(GError) error = NULL;
  ElanLegacyScanResult result;
  guint8 reply[2] = { 0x40, 0x00 };
  guint slot;
  guint status;

  for (status = 0; status < 256; status++)
    {
      reply[1] = status;
      g_assert_true (elan_legacy_parse_scan (reply, 2, &result, &slot, &error));
      g_assert_no_error (error);

      if (status < ELAN_LEGACY_MAX_PRINTS)
        {
          g_assert_cmpint (result, ==, ELAN_LEGACY_SCAN_MATCH);
          g_assert_cmpuint (slot, ==, status);
        }
      else if (status == 0xfd)
        {
          g_assert_cmpint (result, ==, ELAN_LEGACY_SCAN_NO_MATCH);
        }
      else if (status == 0xfb)
        {
          g_assert_cmpint (result, ==, ELAN_LEGACY_SCAN_RETRY_REMOVE);
        }
      else if (status >= 0x41 && status <= 0x44)
        {
          g_assert_cmpint (result, ==, ELAN_LEGACY_SCAN_RETRY_CENTER);
        }
      else
        {
          g_assert_cmpint (result, ==, ELAN_LEGACY_SCAN_RETRY);
        }
    }

  reply[0] = 0x43;
  g_assert_false (elan_legacy_parse_scan (reply, 2, &result, &slot, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_parse_enroll_delete (void)
{
  g_autoptr(GError) error = NULL;
  const guint8 ok[] = { 0x40, 0x00 }, retry[] = { 0x40, 0x41 };
  const guint8 missing[] = { 0x40, 0xfe }, refused[] = { 0x40, 0x01 };
  gboolean accepted = FALSE;

  g_assert_true (elan_legacy_parse_enroll (ok, 2, &accepted, &error));
  g_assert_true (accepted);
  g_assert_true (elan_legacy_parse_enroll (retry, 2, &accepted, &error));
  g_assert_false (accepted);
  g_assert_false (elan_legacy_parse_enroll (ok, 1, &accepted, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  g_assert_true (elan_legacy_parse_delete (ok, 2, &error));
  g_assert_false (elan_legacy_parse_delete (missing, 2, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_NOT_FOUND);
  g_clear_error (&error);
  g_assert_false (elan_legacy_parse_delete (refused, 2, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_parse_info (void)
{
  g_autoptr(GError) error = NULL;
  guint8 reply[ELAN_LEGACY_REPLY_MAX];
  const guint8 *uid;
  gsize uid_len, len;

  len = info_reply (reply, UID, ELAN_LEGACY_REPLY_MAX);
  g_assert_true (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_no_error (error);
  g_assert_cmpmem (uid, uid_len, UID, UID_LEN);

  len = info_reply (reply, UID, ELAN_LEGACY_INFO_SHORT);
  g_assert_true (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_cmpmem (uid, uid_len, UID, UID_LEN);

  /* Not written by libfprint: accepted, but without an identity. */
  len = info_reply (reply, "WIN-0000000000000000000000000", ELAN_LEGACY_REPLY_MAX);
  g_assert_true (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_null (uid);
  g_assert_cmpuint (uid_len, ==, 0);

  len = info_reply (reply, UID, ELAN_LEGACY_REPLY_MAX);
  reply[3] = 0x01;
  g_assert_true (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_null (uid);

  memset (reply, 0, sizeof (reply));
  reply[0] = 0x40;
  g_assert_false (elan_legacy_parse_info (reply, ELAN_LEGACY_REPLY_MAX, &uid, &uid_len, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  memset (reply + 2, 0xff, sizeof (reply) - 2);
  g_assert_false (elan_legacy_parse_info (reply, ELAN_LEGACY_REPLY_MAX, &uid, &uid_len, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  len = info_reply (reply, UID, ELAN_LEGACY_REPLY_MAX);
  reply[6] = ELAN_LEGACY_UID_MAX + 1;
  g_assert_false (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  len = info_reply (reply, "FP1-20261328-2-1A2B3C4D-tester", ELAN_LEGACY_REPLY_MAX);
  g_assert_false (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  len = info_reply (reply, UID, ELAN_LEGACY_REPLY_MAX);
  reply[1] = 0x01;
  g_assert_false (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
  g_clear_error (&error);

  len = info_reply (reply, UID, ELAN_LEGACY_REPLY_MAX);
  g_assert_false (elan_legacy_parse_info (reply, 63, &uid, &uid_len, &error));
  g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
}

static void
test_parse_info_mutations (void)
{
  const gsize sizes[] = { ELAN_LEGACY_INFO_SHORT, ELAN_LEGACY_REPLY_MAX };
  gsize s, position;
  guint value;

  for (s = 0; s < G_N_ELEMENTS (sizes); s++)
    for (position = 0; position < sizes[s]; position++)
      for (value = 0; value < 256; value++)
        {
          g_autoptr(GError) error = NULL;
          g_autofree guint8 *reply = g_malloc (sizes[s]);
          guint8 base[ELAN_LEGACY_REPLY_MAX];
          const guint8 *uid = NULL;
          gsize uid_len = 0;

          info_reply (base, UID, sizes[s]);
          memcpy (reply, base, sizes[s]);
          reply[position] = value;

          if (elan_legacy_parse_info (reply, sizes[s], &uid, &uid_len, &error))
            {
              g_assert_no_error (error);
              if (uid)
                {
                  g_assert_true (uid >= reply && uid + uid_len <= reply + sizes[s]);
                  g_assert_true (elan_legacy_uid_valid (uid, uid_len));
                }
            }
          else
            {
              g_assert_error (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_PROTO);
              g_assert_null (uid);
            }
        }
}

/* Short and oversized replies must be rejected without reading past them. */
static void
test_parse_lengths (void)
{
  gsize len;

  for (len = 0; len <= ELAN_LEGACY_REPLY_MAX; len++)
    {
      g_autofree guint8 *reply = g_malloc0 (MAX (len, 1));
      g_autoptr(GError) error = NULL;
      ElanLegacyScanResult result;
      const guint8 *uid;
      gsize uid_len;
      gboolean flag;
      guint value;

      if (len > 0)
        reply[0] = 0x40;

      g_assert_cmpint (elan_legacy_parse_ready (reply, len, &flag, NULL), ==, len == 2);
      g_assert_cmpint (elan_legacy_parse_ack (reply, len, NULL), ==, len == 2);
      g_assert_cmpint (elan_legacy_parse_count (reply, len, &value, NULL), ==, len == 2);
      g_assert_cmpint (elan_legacy_parse_scan (reply, len, &result, &value, NULL), ==, len == 2);
      g_assert_cmpint (elan_legacy_parse_enroll (reply, len, &flag, NULL), ==, len == 2);
      g_assert_cmpint (elan_legacy_parse_delete (reply, len, NULL), ==, len == 2);
      g_assert_false (elan_legacy_parse_info (reply, len, &uid, &uid_len, &error));
    }
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/elanmoc_legacy/proto/frames", test_frames);
  g_test_add_func ("/elanmoc_legacy/proto/frame-identity", test_frame_identity);
  g_test_add_func ("/elanmoc_legacy/proto/frame-bounds", test_frame_bounds);
  g_test_add_func ("/elanmoc_legacy/proto/uid", test_uid);
  g_test_add_func ("/elanmoc_legacy/proto/parse-simple", test_parse_simple);
  g_test_add_func ("/elanmoc_legacy/proto/firmware-lookup", test_firmware_lookup);
  g_test_add_func ("/elanmoc_legacy/proto/parse-scan", test_parse_scan);
  g_test_add_func ("/elanmoc_legacy/proto/parse-enroll-delete", test_parse_enroll_delete);
  g_test_add_func ("/elanmoc_legacy/proto/parse-info", test_parse_info);
  g_test_add_func ("/elanmoc_legacy/proto/parse-info-mutations", test_parse_info_mutations);
  g_test_add_func ("/elanmoc_legacy/proto/parse-lengths", test_parse_lengths);

  return g_test_run ();
}
