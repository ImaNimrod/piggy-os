executable(
  'factor',
  'factor.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'factor.1.gz',
  input: 'factor.1',
  output: 'factor.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
