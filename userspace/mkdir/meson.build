executable(
  'mkdir',
  'mkdir.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'mkdir.1.gz',
  input: 'mkdir.1',
  output: 'mkdir.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
