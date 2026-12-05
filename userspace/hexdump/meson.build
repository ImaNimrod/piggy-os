executable(
  'hexdump',
  'hexdump.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'hexdump.1.gz',
  input: 'hexdump.1',
  output: 'hexdump.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
