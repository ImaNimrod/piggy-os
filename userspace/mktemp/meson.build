executable(
  'mktemp',
  'mktemp.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'mktemp.1.gz',
  input: 'mktemp.1',
  output: 'mktemp.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
