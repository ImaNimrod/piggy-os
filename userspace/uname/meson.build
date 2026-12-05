executable(
  'uname',
  'uname.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'uname.1.gz',
  input: 'uname.1',
  output: 'uname.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
