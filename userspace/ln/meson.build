executable(
  'ln',
  'ln.c',
  dependencies: shared_dep,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'ln.1.gz',
  input: 'ln.1',
  output: 'ln.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
