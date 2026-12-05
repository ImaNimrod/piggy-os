executable(
  'cut',
  'cut.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'cut.1.gz',
  input: 'cut.1',
  output: 'cut.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
