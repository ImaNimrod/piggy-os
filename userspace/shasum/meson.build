executable(
  'sha256sum',
  'shasum.c',
  c_args: ['-DSHA256SUM'],
  dependencies: libsha2_dependency,
  install: true,
)

executable(
  'sha512sum',
  'shasum.c',
  c_args: ['-DSHA512SUM'],
  dependencies: libsha2_dependency,
  install: true,
)

custom_target(
  'sha256sum.1.gz',
  input: 'sha256sum.1',
  output: 'sha256sum.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)

custom_target(
  'sha512sum.1.gz',
  input: 'sha512sum.1',
  output: 'sha512sum.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
