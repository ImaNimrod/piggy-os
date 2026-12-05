executable(
  'ls',
  'ls.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'ls.1.gz',
  input: 'ls.1',
  output: 'ls.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
