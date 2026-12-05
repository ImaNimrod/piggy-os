executable(
  'true',
  'true.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'true.1.gz',
  input: 'true.1',
  output: 'true.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
