executable(
  'mv',
  'mv.c',
  dependencies: shared_dep,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'mv.1.gz',
  input: 'mv.1',
  output: 'mv.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
