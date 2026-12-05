executable(
  'mount',
  'mount.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'mount.8.gz',
  input: 'mount.8',
  output: 'mount.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)
