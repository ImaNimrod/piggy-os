executable(
  'ifconf',
  'ifconf.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'ifconf.8.gz',
  input: 'ifconf.8',
  output: 'ifconf.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)
