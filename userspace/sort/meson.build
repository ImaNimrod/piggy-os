executable(
  'sort',
  'sort.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'sort.1.gz',
  input: 'sort.1',
  output: 'sort.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
