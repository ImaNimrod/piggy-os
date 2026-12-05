executable(
  'stat',
  'stat.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'stat.1.gz',
  input: 'stat.1',
  output: 'stat.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
