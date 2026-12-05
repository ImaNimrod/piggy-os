executable(
  'rmdir',
  'rmdir.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'rmdir.1.gz',
  input: 'rmdir.1',
  output: 'rmdir.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
