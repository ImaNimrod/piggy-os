executable(
  'ntpd',
  'ntpd.c',
  dependencies: libconfig_dependency,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'ntpd.8.gz',
  input: 'ntpd.8',
  output: 'ntpd.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)

custom_target(
  'ntpd.conf.5.gz',
  input: 'ntpd.conf.5',
  output: 'ntpd.conf.5.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man5',
)
