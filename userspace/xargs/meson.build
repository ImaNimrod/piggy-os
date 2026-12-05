executable(
  'xargs',
  'xargs.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'xargs.1.gz',
  input: 'xargs.1',
  output: 'xargs.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
