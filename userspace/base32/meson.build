executable(
  'base32',
  'base32.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'base32.1.gz',
  input: 'base32.1',
  output: 'base32.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
