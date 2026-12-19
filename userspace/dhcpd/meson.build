executable(
  'dhcpd',
  'dhcpd.c',
  dependencies: libconfig_dependency,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'dhcpd.8.gz',
  input: 'dhcpd.8',
  output: 'dhcpd.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)

custom_target(
  'dhcpd.conf.5.gz',
  input: 'dhcpd.conf.5',
  output: 'dhcpd.conf.5.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man5',
)
