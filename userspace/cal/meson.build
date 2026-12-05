executable(
  'cal',
  'cal.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'cal.1.gz',
  input: 'cal.1',
  output: 'cal.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
