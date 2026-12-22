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

#include <json-glib/json-glib.h>

#include "harness.h"
#include "drivers/elanmoc_legacy/elanmoc_legacy.h"

#define WAIT_LIMIT_S 10

static gboolean
wait_limit (gpointer unused)
{
  g_error ("Timed out waiting for the driver");
}

GAsyncResult *
wait_result (GAsyncResult **slot)
{
  guint limit = g_timeout_add_seconds (WAIT_LIMIT_S, wait_limit, NULL);

  while (!*slot)
    g_main_context_iteration (NULL, TRUE);

  g_source_remove (limit);
  return *slot;
}

void
store_result (GObject *object, GAsyncResult *result, gpointer slot)
{
  *(GAsyncResult **) slot = g_object_ref (result);
}

void
run_pending (void)
{
  while (g_main_context_iteration (NULL, FALSE))
    ;
}

FpPrint *
make_print (FpDevice *device, const char *uid)
{
  return make_print_full (device, 0, uid);
}

FpPrint *
make_print_full (FpDevice *device, guint8 reserved, const char *uid)
{
  FpPrint *print = g_object_ref_sink (fp_print_new (device));
  GVariant *uid_variant = g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, uid, strlen (uid), 1);

  fpi_print_set_type (print, FPI_PRINT_RAW);
  fpi_print_set_device_stored (print, TRUE);
  g_object_set (print,
                "fpi-data", g_variant_new ("(yy@ay)", reserved, 0, uid_variant),
                "description", uid,
                NULL);
  if (g_str_has_prefix (uid, "FP1-"))
    g_assert_true (fpi_print_fill_from_user_id (print, uid));
  return print;
}

static void
initialized (GObject *object, GAsyncResult *result, gpointer slot)
{
  store_result (object, result, slot);
}

/* The default probe runs in the shared library, next to the static copy used here. */
static void
probe (FpDevice *device)
{
  fpi_device_probe_complete (device, NULL, NULL, NULL);
}

void
fixture_setup (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GTypeClass) type_class = g_type_class_ref (fpi_device_elanmoc_legacy_get_type ());
  g_autoptr(GError) error = NULL;
  g_autoptr(JsonParser) parser = json_parser_new ();
  g_autoptr(GPtrArray) devices = NULL;
  g_autoptr(GAsyncResult) result = NULL;
  const TestFirmware *firmware = data;

  if (firmware)
    script_firmware (firmware->version, firmware->mode);

  g_setenv ("FP_DEVICE_EMULATION", "1", TRUE);
  FP_DEVICE_CLASS (type_class)->probe = probe;

  fixture->usb_context = g_object_new (G_USB_TYPE_CONTEXT, NULL);
  g_assert_true (json_parser_load_from_data (parser,
                                             "{\"UsbDevices\":[{\"PlatformId\":\"elanmoc-legacy-test\","
                                             "\"IdVendor\":1267,\"IdProduct\":3166}]}",
                                             -1, &error));
  g_assert_true (g_usb_context_load (fixture->usb_context,
                                     json_node_get_object (json_parser_get_root (parser)),
                                     &error));
  g_assert_no_error (error);

  devices = g_usb_context_get_devices (fixture->usb_context);
  g_assert_cmpuint (devices->len, ==, 1);

  fixture->device = g_object_new (fpi_device_elanmoc_legacy_get_type (),
                                  "fpi-usb-device", g_ptr_array_index (devices, 0),
                                  NULL);
  g_async_initable_init_async (G_ASYNC_INITABLE (fixture->device), G_PRIORITY_DEFAULT,
                               NULL, initialized, &result);
  g_assert_true (g_async_initable_init_finish (G_ASYNC_INITABLE (fixture->device),
                                               wait_result (&result), &error));
  g_assert_no_error (error);
}

void
fixture_setup_open (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  fixture_setup (fixture, data);
  script_open (1);
  g_assert_true (fp_device_open_sync (fixture->device, NULL, &error));
  g_assert_no_error (error);
}

void
fixture_teardown (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  run_pending ();
  if (fp_device_is_open (fixture->device))
    {
      script_close ();
      g_assert_true (fp_device_close_sync (fixture->device, NULL, &error));
      g_assert_no_error (error);
    }
  transcript_finish ();

  g_clear_object (&fixture->device);
  g_object_run_dispose (G_OBJECT (fixture->usb_context));
  g_clear_object (&fixture->usb_context);
}
