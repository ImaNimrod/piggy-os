executable(
  'printf',
  'printf.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'printf.1.gz',
  input: 'printf.1',
  output: 'printf.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
