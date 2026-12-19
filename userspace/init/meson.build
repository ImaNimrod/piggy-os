executable(
  'init',
  'init.c',
  dependencies: libconfig_dependency,
  install: true,
  install_dir: get_option('bindir'),
)

install_data(
  'reboot.sh',
  install_dir: get_option('bindir'),
  rename: 'reboot',
)

install_data(
  'shutdown.sh',
  install_dir: get_option('bindir'),
  rename: 'shutdown',
)

custom_target(
  'init.8.gz',
  input: 'init.8',
  output: 'init.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)

custom_target(
  'rc.conf.5.gz',
  input: 'rc.conf.5',
  output: 'rc.conf.5.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man5',
)
