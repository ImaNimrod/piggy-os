executable(
  'realpath',
  'realpath.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'realpath.1.gz',
  input: 'realpath.1',
  output: 'realpath.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
