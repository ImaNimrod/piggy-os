executable(
  'env',
  'env.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'env.1.gz',
  input: 'env.1',
  output: 'env.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
