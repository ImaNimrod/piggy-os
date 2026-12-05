executable(
  'man',
  'man.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'man.1.gz',
  input: 'man.1',
  output: 'man.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
