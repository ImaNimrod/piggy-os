executable(
  'echo',
  'echo.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'echo.1.gz',
  input: 'echo.1',
  output: 'echo.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
