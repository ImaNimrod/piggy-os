executable(
  'uniq',
  'uniq.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'uniq.1.gz',
  input: 'uniq.1',
  output: 'uniq.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
