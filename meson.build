project(
  'discordrp-mpris',
  'c',
  version: '1.0.0',
  default_options: ['c_std=c11', 'warning_level=2'],
)

add_project_arguments('-D_GNU_SOURCE', language: 'c')

deps = [
  dependency('libcjson'),
  dependency('dbus-1'),
  dependency('libcurl'),
]

core_sources = files(
  'src/app.c',
  'src/config.c',
  'src/discord.c',
  'src/format.c',
  'src/image.c',
  'src/log.c',
  'src/mpris.c',
  'src/toml.c',
  'src/util.c',
)

executable(
  'discordrp-mpris',
  core_sources + files('src/main.c'),
  dependencies: deps,
  install: true,
)

install_data('config.toml', install_dir: get_option('prefix') / 'share/discordrp-mpris')
install_data(
  'systemd/discordrp-mpris.service',
  install_dir: get_option('prefix') / 'lib/systemd/user',
)

test(
  'core',
  executable('test-core', core_sources + files('tests/test_core.c'), dependencies: deps),
)

test(
  'ipc',
  executable(
    'test-ipc',
    files('src/discord.c', 'src/log.c', 'src/util.c', 'tests/test_ipc.c'),
    dependencies: deps,
  ),
)
