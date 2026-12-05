executable(
  'uptime',
  'uptime.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'uptime.1.gz',
  input: 'uptime.1',
  output: 'uptime.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
