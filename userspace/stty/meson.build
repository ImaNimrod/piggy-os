executable(
  'stty',
  'stty.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'stty.1.gz',
  input: 'stty.1',
  output: 'stty.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
