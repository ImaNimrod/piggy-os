executable(
  'truncate',
  'truncate.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'truncate.1.gz',
  input: 'truncate.1',
  output: 'truncate.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
