executable(
  'grep',
  'grep.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'grep.1.gz',
  input: 'grep.1',
  output: 'grep.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
