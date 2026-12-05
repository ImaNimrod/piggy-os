executable(
  'mkfifo',
  'mkfifo.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'mkfifo.1.gz',
  input: 'mkfifo.1',
  output: 'mkfifo.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
