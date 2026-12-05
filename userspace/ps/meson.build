executable(
  'ps',
  'ps.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'ps.1.gz',
  input: 'ps.1',
  output: 'ps.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
