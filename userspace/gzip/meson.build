zlib = subproject('zlib')
zlib_dep = zlib.get_variable('zlib_dependency')

executable(
  'gzip',
  'gzip.c',
  dependencies: zlib_dep,
  install: true,
  install_dir: get_option('bindir'),
)

install_data(
  'gunzip.sh',
  install_dir: get_option('bindir'),
  rename: 'gunzip',
)

install_data(
  'zcat.sh',
  install_dir: get_option('bindir'),
  rename: 'zcat',
)

custom_target(
  'gzip.1.gz',
  input: 'gzip.1',
  output: 'gzip.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
