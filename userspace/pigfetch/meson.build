executable(
  'pigfetch',
  'pigfetch.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'pigfetch.1.gz',
  input: 'pigfetch.1',
  output: 'pigfetch.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
