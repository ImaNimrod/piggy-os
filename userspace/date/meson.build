executable(
  'date',
  'date.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'date.1.gz',
  input: 'date.1',
  output: 'date.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
