executable(
  'pwd',
  'pwd.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'pwd.1.gz',
  input: 'pwd.1',
  output: 'pwd.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
