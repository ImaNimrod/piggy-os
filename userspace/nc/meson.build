executable(
  'nc',
  'nc.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'nc.1.gz',
  input: 'nc.1',
  output: 'nc.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
