executable(
  'seq',
  'seq.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'seq.1.gz',
  input: 'seq.1',
  output: 'seq.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
