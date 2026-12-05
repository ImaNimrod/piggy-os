executable(
  'tail',
  'tail.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'tail.1.gz',
  input: 'tail.1',
  output: 'tail.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
