executable(
  'which',
  'which.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'which.1.gz',
  input: 'which.1',
  output: 'which.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
