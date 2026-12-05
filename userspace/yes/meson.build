executable(
  'yes',
  'yes.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'yes.1.gz',
  input: 'yes.1',
  output: 'yes.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
