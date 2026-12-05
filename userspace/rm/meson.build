executable(
  'rm',
  'rm.c',
  dependencies: shared_dep,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'rm.1.gz',
  input: 'rm.1',
  output: 'rm.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
