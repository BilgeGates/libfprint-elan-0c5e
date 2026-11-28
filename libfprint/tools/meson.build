elanmoc_legacy_migrate = executable('elanmoc-legacy-migrate',
    'elanmoc-legacy-migrate.c',
    dependencies: [libfprint_dep, glib_dep],
    c_args: common_cflags,
    install: true,
    install_dir: get_option('libexecdir') / meson.project_name(),
)
