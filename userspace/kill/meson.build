executable(
  'kill',
  'kill.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'kill.1.gz',
  input: 'kill.1',
  output: 'kill.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
