executable(
  'more',
  'more.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'more.1.gz',
  input: 'more.1',
  output: 'more.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
