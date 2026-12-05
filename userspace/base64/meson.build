executable(
  'base64',
  'base64.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'base64.1.gz',
  input: 'base64.1',
  output: 'base64.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
