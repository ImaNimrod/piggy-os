executable(
  'expr',
  'expr.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'expr.1.gz',
  input: 'expr.1',
  output: 'expr.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
