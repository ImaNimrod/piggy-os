executable(
  'touch',
  'touch.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'touch.1.gz',
  input: 'touch.1',
  output: 'touch.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
