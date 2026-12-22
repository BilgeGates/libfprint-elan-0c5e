/*
 * Scripted USB harness for the ELAN 04f3:0c5e driver tests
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

#include "drivers_api.h"

/* Each test scripts the exact USB traffic; any mismatch or leftover step fails. */

#define TEST_UID "FP1-20261128-2-1A2B3C4D-tester"
#define OTHER_UID "FP1-20261128-2-99999999-tester"

typedef void (*StepHook) (gpointer data);

/* Passed as test data to run a test against another firmware. */
typedef struct
{
  const char *version;
  const char *mode;
} TestFirmware;

extern const TestFirmware firmware_0302;

void expect_out (const char *hex);
void expect_out_identity (guint8 op);
const char *captured_identity (void);
gchar      *identity_hex (guint8      op,
                          const char *uid);
void expect_out_error (const char *hex,
                       gint        code);
void expect_reply (const char *hex);
void expect_reply_error (gint code);
void expect_reply_info (const char *uid,
                        gsize       len);
void expect_scan (const char *hex);
void expect_scan_hold (void);
void expect_scan_error (gint code);
void expect_reset (void);
void expect_reset_error (gint code);
void expect_claim (void);
void expect_claim_error (gint code);
void expect_release (void);
void expect_release_error (gint code);
void expect_drain_empty (void);
void expect_drain_stale (const char *hex);
void after_last_step (StepHook hook,
                      gpointer data);

void script_firmware (const char *version,
                      const char *mode);
void expect_firmware (void);
void expect_mode_out (void);
void expect_mode (void);
void script_init_start (void);
void script_handshake (guint count);
void script_open (guint count);
void script_close (void);
void script_identify (guint count);

void     transcript_finish (void);
gboolean scan_is_held (void);
void     scan_release (const char *hex);

typedef struct
{
  GUsbContext *usb_context;
  FpDevice    *device;
} Fixture;

void fixture_setup (Fixture      *fixture,
                    gconstpointer data);
void fixture_setup_open (Fixture      *fixture,
                         gconstpointer data);
void fixture_teardown (Fixture      *fixture,
                       gconstpointer data);

FpPrint      *make_print (FpDevice   *device,
                          const char *uid);
FpPrint      *make_print_full (FpDevice   *device,
                               guint8      reserved,
                               const char *uid);
GAsyncResult *wait_result (GAsyncResult **slot);
void          store_result (GObject      *object,
                            GAsyncResult *result,
                            gpointer      slot);
void          run_pending (void);
