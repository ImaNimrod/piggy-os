executable(
  'chroot',
  'chroot.c',
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'chroot.1.gz',
  input: 'chroot.1',
  output: 'chroot.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
