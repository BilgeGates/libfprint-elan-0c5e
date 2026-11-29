/*
 * ELAN 04f3:0c5e driver: definitions shared by its source files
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

#include "elanmoc_legacy.h"
#include "elanmoc_legacy_proto.h"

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

void     legacy_exchange (FpiDeviceElanmocLegacy *self,
                          const ElanLegacyFrame  *frame,
                          ExchangeKind            kind,
                          gsize                   reply_len,
                          ReplyCallback           callback);
void     legacy_exchange_checked (FpiDeviceElanmocLegacy *self,
                                  const ElanLegacyFrame  *frame,
                                  gsize                   reply_len,
                                  ReplyCheck              check);
void     legacy_exchange_command (FpiDeviceElanmocLegacy *self,
                                  ElanLegacyOp            op,
                                  gsize                   reply_len,
                                  ReplyCallback           callback);
void     legacy_count_cb (FpiDeviceElanmocLegacy *self,
                          const guint8           *reply,
                          gsize                   len,
                          GError                 *error);
void     legacy_start_drain (FpiDeviceElanmocLegacy *self);
void     legacy_start_scan (FpiDeviceElanmocLegacy *self,
                            const ElanLegacyFrame  *frame,
                            ReplyCallback           callback);
gboolean legacy_scan_interrupted (FpiDeviceElanmocLegacy *self,
                                  GError                 *error);
gboolean legacy_release_interface (FpiDeviceElanmocLegacy *self,
                                   GError                **error);
GError  *legacy_cancelled_error (void);
gboolean legacy_task_cancelled (FpiDeviceElanmocLegacy *self);
void     legacy_suspend_park (FpiDeviceElanmocLegacy *self);

void     legacy_task_done (FpiSsm   *ssm,
                           FpDevice *device,
                           GError   *error);
void     legacy_start_init (FpiDeviceElanmocLegacy *self,
                            FpiSsm                 *parent);
void     legacy_identify_restart (FpiDeviceElanmocLegacy *self);
void     legacy_print_set_identity (FpPrint      *print,
                                    const guint8 *uid,
                                    gsize         uid_len);

void     elanmoc_legacy_identify (FpDevice *device);
void     elanmoc_legacy_enroll (FpDevice *device);
void     elanmoc_legacy_delete (FpDevice *device);
void     elanmoc_legacy_clear_storage (FpDevice *device);
