executable(
  'roff',
  'roff.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'roff.1.gz',
  input: 'roff.1',
  output: 'roff.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
