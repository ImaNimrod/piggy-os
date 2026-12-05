executable(
  'tty',
  'tty.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'tty.1.gz',
  input: 'tty.1',
  output: 'tty.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
