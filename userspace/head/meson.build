executable(
  'head',
  'head.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'head.1.gz',
  input: 'head.1',
  output: 'head.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
