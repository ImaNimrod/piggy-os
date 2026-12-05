executable(
  'shuf',
  'shuf.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'shuf.1.gz',
  input: 'shuf.1',
  output: 'shuf.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
