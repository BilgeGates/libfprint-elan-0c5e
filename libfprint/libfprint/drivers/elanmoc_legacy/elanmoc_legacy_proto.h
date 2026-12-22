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

#pragma once

#include <glib.h>

#define ELAN_LEGACY_EP_CMD_OUT 0x01
#define ELAN_LEGACY_EP_CMD_IN 0x83
#define ELAN_LEGACY_EP_SCAN_IN 0x84

#define ELAN_LEGACY_SENSOR_SIZE 0x4f
#define ELAN_LEGACY_MAX_PRINTS 10
#define ELAN_LEGACY_ENROLL_STAGES 9
#define ELAN_LEGACY_UID_MIN 24
#define ELAN_LEGACY_UID_MAX 57

#define ELAN_LEGACY_FRAME_MAX 72
#define ELAN_LEGACY_REPLY_MAX 71
#define ELAN_LEGACY_INFO_SHORT 64

typedef enum {
  ELAN_LEGACY_OP_READY = 0x00,
  ELAN_LEGACY_OP_ENROLL = 0x01,
  ELAN_LEGACY_OP_ABORT = 0x02,
  ELAN_LEGACY_OP_IDENTIFY = 0x03,
  ELAN_LEGACY_OP_COUNT = 0x04,
  ELAN_LEGACY_OP_COMMIT = 0x11,
  ELAN_LEGACY_OP_INFO = 0x12,
  ELAN_LEGACY_OP_DELETE = 0x13,
  ELAN_LEGACY_OP_MODE = 0x14,
  ELAN_LEGACY_OP_CLEAR = 0x98,
} ElanLegacyOp;

typedef struct
{
  guint8 data[ELAN_LEGACY_FRAME_MAX];
  gsize  len;
} ElanLegacyFrame;

typedef struct
{
  guint16 version;
  guint8  mode;
} ElanLegacyFirmware;

typedef enum {
  ELAN_LEGACY_SCAN_MATCH,
  ELAN_LEGACY_SCAN_NO_MATCH,
  ELAN_LEGACY_SCAN_RETRY_CENTER,
  ELAN_LEGACY_SCAN_RETRY_REMOVE,
  ELAN_LEGACY_SCAN_RETRY,
} ElanLegacyScanResult;

void     elan_legacy_frame_command (ElanLegacyFrame *frame,
                                    ElanLegacyOp     op);
void     elan_legacy_frame_firmware (ElanLegacyFrame *frame);
void     elan_legacy_frame_dimensions (ElanLegacyFrame *frame);
void     elan_legacy_frame_mode (ElanLegacyFrame *frame,
                                 guint8           mode);
void     elan_legacy_frame_info (ElanLegacyFrame *frame,
                                 guint            slot);
void     elan_legacy_frame_enroll (ElanLegacyFrame *frame,
                                   guint            count,
                                   guint            stage);
gboolean elan_legacy_frame_identity (ElanLegacyFrame *frame,
                                     ElanLegacyOp     op,
                                     const guint8    *uid,
                                     gsize            uid_len,
                                     GError         **error);

const ElanLegacyFirmware *elan_legacy_firmware_lookup (guint16 version);

gboolean elan_legacy_uid_valid (const guint8 *uid,
                                gsize         uid_len);

gboolean elan_legacy_parse_ready (const guint8 *reply,
                                  gsize         len,
                                  gboolean     *ready,
                                  GError      **error);
gboolean elan_legacy_parse_ack (const guint8 *reply,
                                gsize         len,
                                GError      **error);
gboolean elan_legacy_parse_firmware (const guint8 *reply,
                                     gsize         len,
                                     guint16      *version,
                                     GError      **error);
gboolean elan_legacy_parse_dimensions (const guint8 *reply,
                                       gsize         len,
                                       GError      **error);
gboolean elan_legacy_parse_count (const guint8 *reply,
                                  gsize         len,
                                  guint        *count,
                                  GError      **error);
gboolean elan_legacy_parse_scan (const guint8         *reply,
                                 gsize                 len,
                                 ElanLegacyScanResult *result,
                                 guint                *slot,
                                 GError              **error);
gboolean elan_legacy_parse_enroll (const guint8 *reply,
                                   gsize         len,
                                   gboolean     *accepted,
                                   GError      **error);
gboolean elan_legacy_parse_delete (const guint8 *reply,
                                   gsize         len,
                                   GError      **error);
gboolean elan_legacy_parse_info (const guint8  *reply,
                                 gsize          len,
                                 const guint8 **uid,
                                 gsize         *uid_len,
                                 GError       **error);
