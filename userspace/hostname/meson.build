executable(
  'hostname',
  'hostname.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'hostname.1.gz',
  input: 'hostname.1',
  output: 'hostname.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
