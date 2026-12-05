executable(
  'tree',
  'tree.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'tree.1.gz',
  input: 'tree.1',
  output: 'tree.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
