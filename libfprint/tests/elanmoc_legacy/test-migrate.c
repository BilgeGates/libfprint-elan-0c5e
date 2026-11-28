/*
 * Tests for elanmoc-legacy-migrate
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

#include <glib/gstdio.h>
#include <string.h>
#include <sys/wait.h>

#include "fpi-print.h"

#define UID "FP1-20261128-2-1A2B3C4D-tester"

typedef struct
{
  gchar *storage;
  gchar *source;
  gchar *target;
} Fixture;

static void
write_print (const gchar *path, const gchar *driver, const gchar *description)
{
  g_autoptr(GDate) date = g_date_new_dmy (28, G_DATE_NOVEMBER, 2026);
  g_autoptr(GVariant) data = NULL;
  g_autoptr(FpPrint) print = NULL;
  g_autofree guchar *serialized = NULL;
  g_autofree gchar *dir = g_path_get_dirname (path);
  g_autoptr(GError) error = NULL;
  gsize length;

  data = g_variant_ref_sink (g_variant_new ("(yy@ay)", 0, 0,
                                            g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE,
                                                                       description,
                                                                       strlen (description), 1)));
  print = g_object_new (FP_TYPE_PRINT,
                        "driver", driver,
                        "device-id", "0",
                        "device-stored", TRUE,
                        "fpi-type", FPI_PRINT_RAW,
                        "fpi-data", data,
                        "username", "tester",
                        "finger", FP_FINGER_RIGHT_INDEX,
                        "description", description,
                        "enroll-date", date,
                        NULL);

  g_assert_true (fp_print_serialize (print, &serialized, &length, &error));
  g_assert_no_error (error);
  g_assert_cmpint (g_mkdir_with_parents (dir, 0700), ==, 0);
  g_assert_true (g_file_set_contents (path, (const gchar *) serialized, length, &error));
}

static gint
run_tool (const gchar *option, const gchar *storage, gchar **output)
{
  const gchar *tool = g_getenv ("ELANMOC_LEGACY_MIGRATE");
  const gchar *argv[] = { tool, option ? option : storage, option ? storage : NULL, NULL };

  g_autoptr(GError) error = NULL;
  gint status;

  g_assert_nonnull (tool);
  g_assert_true (g_spawn_sync (NULL, (gchar **) argv, NULL, G_SPAWN_DEFAULT, NULL, NULL,
                               output, NULL, &status, &error));
  g_assert_no_error (error);
  return WIFEXITED (status) ? WEXITSTATUS (status) : -1;
}

static void
fixture_setup (Fixture *fixture, gconstpointer data)
{
  g_autoptr(GError) error = NULL;

  fixture->storage = g_dir_make_tmp ("elanmoc-legacy-migrate-XXXXXX", &error);
  g_assert_no_error (error);
  fixture->source = g_build_filename (fixture->storage, "tester", "elanmoc", "0", "7", NULL);
  fixture->target = g_build_filename (fixture->storage, "tester", "elanmoc_legacy", "0", "7", NULL);
}

static void
remove_tree (const gchar *path)
{
  g_autoptr(GDir) dir = g_dir_open (path, 0, NULL);
  const gchar *name;

  while (dir && (name = g_dir_read_name (dir)))
    {
      g_autofree gchar *child = g_build_filename (path, name, NULL);

      if (g_file_test (child, G_FILE_TEST_IS_DIR))
        remove_tree (child);
      else
        g_assert_cmpint (g_unlink (child), ==, 0);
    }
  g_assert_cmpint (g_rmdir (path), ==, 0);
}

static void
fixture_teardown (Fixture *fixture, gconstpointer data)
{
  remove_tree (fixture->storage);
  g_free (fixture->storage);
  g_free (fixture->source);
  g_free (fixture->target);
}

static void
test_migrate (Fixture *fixture, gconstpointer data)
{
  g_autofree guchar *contents = NULL;
  g_autofree gchar *output = NULL;

  g_autoptr(FpPrint) print = NULL;
  g_autoptr(GVariant) migrated_data = NULL;
  g_autoptr(GVariant) expected_data = NULL;
  g_autoptr(GDate) expected_date = g_date_new_dmy (28, G_DATE_NOVEMBER, 2026);
  g_autoptr(GError) error = NULL;
  gsize length;

  write_print (fixture->source, "elanmoc", UID);
  g_assert_cmpint (run_tool (NULL, fixture->storage, &output), ==, 0);
  g_assert_nonnull (strstr (output, "1 print(s) migrated, 0 skipped"));

  g_assert_true (g_file_get_contents (fixture->target, (gchar **) &contents, &length, &error));
  print = fp_print_deserialize (contents, length, &error);
  g_assert_no_error (error);

  g_assert_cmpstr (fp_print_get_driver (print), ==, "elanmoc_legacy");
  g_assert_cmpstr (fp_print_get_device_id (print), ==, "0");
  g_assert_true (fp_print_get_device_stored (print));
  g_assert_cmpstr (fp_print_get_description (print), ==, UID);
  g_assert_cmpstr (fp_print_get_username (print), ==, "tester");
  g_assert_cmpint (fp_print_get_finger (print), ==, FP_FINGER_RIGHT_INDEX);
  g_assert_cmpint (g_date_compare (fp_print_get_enroll_date (print), expected_date), ==, 0);

  g_object_get (print, "fpi-data", &migrated_data, NULL);
  expected_data = g_variant_ref_sink (g_variant_new ("(yy@ay)", 0, 0,
                                                     g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, UID,
                                                                                strlen (UID), 1)));
  g_assert_true (g_variant_equal (migrated_data, expected_data));

  g_assert_true (g_file_test (fixture->source, G_FILE_TEST_EXISTS));
}

static void
test_rerun (Fixture *fixture, gconstpointer data)
{
  g_autofree gchar *first = NULL;
  g_autofree gchar *second = NULL;

  write_print (fixture->source, "elanmoc", UID);
  g_assert_cmpint (run_tool (NULL, fixture->storage, &first), ==, 0);
  g_assert_cmpint (run_tool (NULL, fixture->storage, &second), ==, 0);
  g_assert_nonnull (strstr (second, "already migrated"));
  g_assert_nonnull (strstr (second, "0 print(s) migrated, 0 skipped"));
}

static void
test_foreign_print (Fixture *fixture, gconstpointer data)
{
  g_autofree gchar *output = NULL;

  write_print (fixture->source, "elanmoc", "WIN-S-1-5-21-0000000000-000");
  g_assert_cmpint (run_tool (NULL, fixture->storage, &output), ==, 1);
  g_assert_false (g_file_test (fixture->target, G_FILE_TEST_EXISTS));
}

static void
test_dry_run (Fixture *fixture, gconstpointer data)
{
  g_autofree gchar *output = NULL;

  write_print (fixture->source, "elanmoc", UID);
  g_assert_cmpint (run_tool ("--dry-run", fixture->storage, &output), ==, 0);
  g_assert_nonnull (strstr (output, "would migrate"));
  g_assert_false (g_file_test (fixture->target, G_FILE_TEST_EXISTS));
}

static void
test_conflicting_target (Fixture *fixture, gconstpointer data)
{
  g_autofree gchar *output = NULL;
  g_autofree gchar *before = NULL;
  g_autofree gchar *after = NULL;
  gsize before_len, after_len;

  write_print (fixture->source, "elanmoc", UID);
  write_print (fixture->target, "elanmoc_legacy", "FP1-20261128-2-99999999-tester");
  g_assert_true (g_file_get_contents (fixture->target, &before, &before_len, NULL));

  g_assert_cmpint (run_tool (NULL, fixture->storage, &output), ==, 1);
  g_assert_true (g_file_get_contents (fixture->target, &after, &after_len, NULL));
  g_assert_cmpmem (before, before_len, after, after_len);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

#define ADD(path, test) \
  g_test_add ("/elanmoc_legacy/migrate/" path, Fixture, NULL, fixture_setup, test, fixture_teardown)

  ADD ("ok", test_migrate);
  ADD ("rerun", test_rerun);
  ADD ("foreign-print", test_foreign_print);
  ADD ("dry-run", test_dry_run);
  ADD ("conflicting-target", test_conflicting_target);

  return g_test_run ();
}
