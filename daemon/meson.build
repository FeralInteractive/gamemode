# Main daemon
daemon_sources = [
    'gamemoded.c',
    'gamemode-context.c',
    'gamemode-ioprio.c',
    'gamemode-sched.c',
    'gamemode-wine.c',
    'gamemode-tests.c',
    'gamemode-gpu.c',
    'gamemode-cpu.c',
    'gamemode-dbus.c',
    'gamemode-config.c',
]

gamemoded_includes = gamemode_headers_includes
gamemoded_includes += config_h_dir

gamemoded = executable(
    'gamemoded',
    sources: daemon_sources,
    c_args: sd_bus_args,
    dependencies: [
        link_daemon_common,
        dep_threads,
        sd_bus_dep,
        inih_dependency,
        libdl,
    ],
    include_directories: [
        gamemoded_includes,
    ],
    install: true,
)

# verify gamemoded compiled properly
test(
    'validate gamemoded compiled properly',
    gamemoded,
    args: ['-v'],
)

# Keep this test on a fake bus: it must never change the host's power profile.
power_profile_tests = executable(
    'gamemode-power-profile-tests',
    sources: ['gamemode-dbus.c', 'gamemode-power-profile-tests.c'],
    c_args: sd_bus_args + ['-ffunction-sections', '-fdata-sections', '-UNDEBUG'],
    link_args: [
        '-Wl,--gc-sections',
        '-Wl,--wrap=sd_bus_open_system',
        '-Wl,--wrap=sd_bus_close',
        '-Wl,--wrap=sd_bus_unref',
        '-Wl,--wrap=sd_bus_call_method',
        '-Wl,--wrap=sd_bus_message_read',
        '-Wl,--wrap=sd_bus_message_unref',
    ],
    dependencies: [link_daemon_common, sd_bus_dep],
    include_directories: gamemoded_includes,
)
test('power profile hold lifecycle', power_profile_tests)
