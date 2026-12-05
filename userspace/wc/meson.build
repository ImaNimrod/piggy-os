executable(
  'wc',
  'wc.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'wc.1.gz',
  input: 'wc.1',
  output: 'wc.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
