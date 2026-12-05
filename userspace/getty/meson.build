executable(
  'getty',
  'getty.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'getty.1.gz',
  input: 'getty.1',
  output: 'getty.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
