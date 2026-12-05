executable(
  'ping',
  'ping.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'ping.8.gz',
  input: 'ping.8',
  output: 'ping.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)
