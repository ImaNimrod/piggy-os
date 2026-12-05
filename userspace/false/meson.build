executable(
  'false',
  'false.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'false.1.gz',
  input: 'false.1',
  output: 'false.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
