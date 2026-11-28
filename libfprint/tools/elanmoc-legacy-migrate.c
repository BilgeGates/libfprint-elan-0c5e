/*
 * Move fprintd prints of the ELAN 04f3:0c5e sensor to the elanmoc_legacy driver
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

/*
 * Releases up to 0.1.x drove this sensor from a patched "elanmoc" driver.
 * fprintd keeps prints under <storage>/<user>/<driver>/<device>/<finger>, so
 * the prints are rewritten for "elanmoc_legacy". The identity stored on the
 * sensor is unchanged, so no new enrollment is needed. Old files are kept.
 */

#include <errno.h>
#include <libfprint/fprint.h>
#include <glib/gstdio.h>
#include <string.h>

#define OLD_DRIVER "elanmoc"
#define NEW_DRIVER "elanmoc_legacy"
#define DEFAULT_STORAGE "/var/lib/fprint"

static gboolean dry_run;

static FpPrint *
convert_print (FpPrint *old, GError **error)
{
  g_autoptr(GVariant) data = NULL;
  g_autoptr(GVariant) uid = NULL;
  const gchar *description = fp_print_get_description (old);
  guint8 reserved0, reserved1;
  gint type;

  g_object_get (old, "fpi-data", &data, "fpi-type", &type, NULL);

  if (g_strcmp0 (fp_print_get_driver (old), OLD_DRIVER) != 0 ||
      !fp_print_get_device_stored (old) ||
      !data || !g_variant_check_format_string (data, "(yy@ay)", FALSE))
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "not an " OLD_DRIVER " on-sensor print");
      return NULL;
    }

  g_variant_get (data, "(yy@ay)", &reserved0, &reserved1, &uid);
  if (reserved0 != 0 || reserved1 != 0 || !g_str_has_prefix (description, "FP1-"))
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "print was not created by the 04f3:0c5e driver");
      return NULL;
    }

  return g_object_new (FP_TYPE_PRINT,
                       "driver", NEW_DRIVER,
                       "device-id", fp_print_get_device_id (old),
                       "device-stored", TRUE,
                       "fpi-type", type,
                       "fpi-data", data,
                       "username", fp_print_get_username (old),
                       "finger", fp_print_get_finger (old),
                       "description", description,
                       "enroll-date", fp_print_get_enroll_date (old),
                       NULL);
}

typedef enum {
  MIGRATE_FAILED,
  MIGRATE_DONE,
  MIGRATE_ALREADY_DONE,
} MigrateResult;

static MigrateResult
migrate_file (const gchar *source, const gchar *target, GError **error)
{
  g_autofree guchar *contents = NULL;
  g_autofree guchar *serialized = NULL;
  g_autofree gchar *existing = NULL;

  g_autoptr(FpPrint) old = NULL;
  g_autoptr(FpPrint) print = NULL;
  g_autofree gchar *target_dir = g_path_get_dirname (target);
  gsize length, serialized_length, existing_length;

  if (!g_file_get_contents (source, (gchar **) &contents, &length, error) ||
      !(old = fp_print_deserialize (contents, length, error)) ||
      !(print = convert_print (old, error)) ||
      !fp_print_serialize (print, &serialized, &serialized_length, error))
    return MIGRATE_FAILED;

  if (g_file_get_contents (target, &existing, &existing_length, NULL))
    {
      if (existing_length == serialized_length &&
          memcmp (existing, serialized, serialized_length) == 0)
        return MIGRATE_ALREADY_DONE;

      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_EXISTS,
                           "a different print already exists at the target");
      return MIGRATE_FAILED;
    }

  if (dry_run)
    return MIGRATE_DONE;

  if (g_mkdir_with_parents (target_dir, 0700) != 0)
    {
      g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno),
                   "cannot create %s: %s", target_dir, g_strerror (errno));
      return MIGRATE_FAILED;
    }

  if (!g_file_set_contents_full (target, (const gchar *) serialized, serialized_length,
                                 G_FILE_SET_CONTENTS_CONSISTENT, 0600, error))
    return MIGRATE_FAILED;

  return MIGRATE_DONE;
}

/* Walks <storage>/<user>/elanmoc/<device>/<finger>; returns the failure count. */
static guint
migrate_tree (const gchar *storage, guint *migrated)
{
  g_autoptr(GDir) users = g_dir_open (storage, 0, NULL);
  const gchar *user;
  guint failures = 0;

  while (users && (user = g_dir_read_name (users)))
    {
      g_autofree gchar *driver_dir = g_build_filename (storage, user, OLD_DRIVER, NULL);
      g_autoptr(GDir) devices = g_dir_open (driver_dir, 0, NULL);
      const gchar *device;

      while (devices && (device = g_dir_read_name (devices)))
        {
          g_autofree gchar *device_dir = g_build_filename (driver_dir, device, NULL);
          g_autoptr(GDir) fingers = g_dir_open (device_dir, 0, NULL);
          const gchar *finger;

          while (fingers && (finger = g_dir_read_name (fingers)))
            {
              g_autofree gchar *source = g_build_filename (device_dir, finger, NULL);
              g_autofree gchar *target = g_build_filename (storage, user, NEW_DRIVER,
                                                           device, finger, NULL);
              g_autoptr(GError) error = NULL;

              switch (migrate_file (source, target, &error))
                {
                case MIGRATE_DONE:
                  g_print ("%s %s -> %s\n", dry_run ? "would migrate" : "migrated", source, target);
                  (*migrated)++;
                  break;

                case MIGRATE_ALREADY_DONE:
                  g_print ("already migrated %s\n", source);
                  break;

                case MIGRATE_FAILED:
                  g_printerr ("skipped %s: %s\n", source, error->message);
                  failures++;
                  break;
                }
            }
        }
    }

  return failures;
}

int
main (int argc, char **argv)
{
  g_autoptr(GOptionContext) context = g_option_context_new ("[STORAGE]");
  g_autoptr(GError) error = NULL;
  const GOptionEntry entries[] = {
    { "dry-run", 'n', 0, G_OPTION_ARG_NONE, &dry_run, "Only report what would change", NULL },
    { NULL }
  };
  const gchar *storage = DEFAULT_STORAGE;
  guint migrated = 0, failures;

  g_option_context_set_summary (context,
                                "Move fprintd prints of the ELAN 04f3:0c5e sensor from the "
                                OLD_DRIVER " driver to " NEW_DRIVER ".\n"
                                "Run as root while fprintd is stopped. Old files are kept.");
  g_option_context_add_main_entries (context, entries, NULL);
  if (!g_option_context_parse (context, &argc, &argv, &error) || argc > 2)
    {
      g_printerr ("%s\n", error ? error->message : "too many arguments");
      return 2;
    }
  if (argc == 2)
    storage = argv[1];

  failures = migrate_tree (storage, &migrated);
  g_print ("%u print(s) %s, %u skipped\n", migrated, dry_run ? "to migrate" : "migrated", failures);

  return failures == 0 ? 0 : 1;
}
