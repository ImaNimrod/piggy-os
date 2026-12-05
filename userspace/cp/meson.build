executable(
  'cp',
  'cp.c',
  dependencies: shared_dep,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'cp.1.gz',
  input: 'cp.1',
  output: 'cp.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
