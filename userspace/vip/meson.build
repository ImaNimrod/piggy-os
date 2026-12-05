vip_sources = files(
  'editor.c',
  'motions.c',
  'vip.c',
)

executable(
  'vip',
  vip_sources,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'vip.1.gz',
  input: 'vip.1',
  output: 'vip.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
