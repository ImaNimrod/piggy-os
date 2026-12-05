executable(
  'dirname',
  'dirname.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'dirname.1.gz',
  input: 'dirname.1',
  output: 'dirname.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
