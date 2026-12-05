executable(
  'cat',
  'cat.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'cat.1.gz',
  input: 'cat.1',
  output: 'cat.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
