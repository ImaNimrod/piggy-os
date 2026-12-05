executable(
  'tee',
  'tee.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'tee.1.gz',
  input: 'tee.1',
  output: 'tee.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
