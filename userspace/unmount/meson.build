executable(
  'unmount',
  'unmount.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'unmount.8.gz',
  input: 'unmount.8',
  output: 'unmount.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)
