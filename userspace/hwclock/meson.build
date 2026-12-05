executable(
  'hwclock',
  'hwclock.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'hwclock.8.gz',
  input: 'hwclock.8',
  output: 'hwclock.8.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man8',
)
