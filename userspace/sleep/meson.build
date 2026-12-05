executable(
  'sleep',
  'sleep.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'sleep.1.gz',
  input: 'sleep.1',
  output: 'sleep.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
