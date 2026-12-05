executable(
  'readlink',
  'readlink.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'readlink.1.gz',
  input: 'readlink.1',
  output: 'readlink.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
