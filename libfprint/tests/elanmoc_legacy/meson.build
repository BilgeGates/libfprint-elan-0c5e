elanmoc_legacy_dir = meson.project_source_root() / 'libfprint' / 'drivers' / 'elanmoc_legacy'

elanmoc_legacy_proto_test = executable('test-elanmoc-legacy-proto',
    sources: ['test-proto.c', elanmoc_legacy_dir / 'elanmoc_legacy_proto.c'],
    dependencies: libfprint_private_dep,
    c_args: common_cflags,
    install: false,
)

test('elanmoc-legacy-proto',
    elanmoc_legacy_proto_test,
    suite: ['unit-tests', 'elanmoc_legacy'],
    env: envs,
)

elanmoc_legacy_test_deps = [libfprint_private_dep, dependency('json-glib-1.0')]
elanmoc_legacy_test_sources = [
    'harness.c',
    'transcript.c',
    elanmoc_legacy_dir / 'elanmoc_legacy.c',
    elanmoc_legacy_dir / 'elanmoc_legacy_match.c',
    elanmoc_legacy_dir / 'elanmoc_legacy_storage.c',
    elanmoc_legacy_dir / 'elanmoc_legacy_usb.c',
    elanmoc_legacy_dir / 'elanmoc_legacy_proto.c',
]

foreach name : ['open', 'verify', 'enroll-delete', 'suspend']
    exe = executable('test-elanmoc-legacy-' + name,
        sources: ['test-' + name + '.c'] + elanmoc_legacy_test_sources,
        dependencies: elanmoc_legacy_test_deps,
        c_args: common_cflags,
        install: false,
    )
    test('elanmoc-legacy-' + name,
        exe,
        suite: ['unit-tests', 'elanmoc_legacy'],
        env: envs,
        timeout: 300,
    )
endforeach

elanmoc_legacy_migrate_test = executable('test-elanmoc-legacy-migrate',
    sources: 'test-migrate.c',
    dependencies: libfprint_private_dep,
    c_args: common_cflags,
    install: false,
)
migrate_envs = envs
migrate_envs.set('ELANMOC_LEGACY_MIGRATE', elanmoc_legacy_migrate.full_path())
test('elanmoc-legacy-migrate',
    elanmoc_legacy_migrate_test,
    depends: elanmoc_legacy_migrate,
    suite: ['unit-tests', 'elanmoc_legacy'],
    env: migrate_envs,
)
