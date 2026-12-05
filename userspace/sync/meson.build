executable(
  'sync',
  'sync.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'sync.1.gz',
  input: 'sync.1',
  output: 'sync.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
