executable(
  'nohup',
  'nohup.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'nohup.1.gz',
  input: 'nohup.1',
  output: 'nohup.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
