executable(
  'clear',
  'clear.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'clear.1.gz',
  input: 'clear.1',
  output: 'clear.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
