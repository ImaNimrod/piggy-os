executable(
  'basename',
  'basename.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'basename.1.gz',
  input: 'basename.1',
  output: 'basename.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
