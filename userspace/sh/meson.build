sh_sources = files(
  'builtins.c',
  'execute.c',
  'history.c',
  'interactive.c',
  'sh.c',
  'tokenizer.c',
)

executable(
  'sh',
  sh_sources,
  install: true,
  install_dir: get_option('bindir'),
)

custom_target(
  'sh.1.gz',
  input: 'sh.1',
  output: 'sh.1.gz',
  command: [
    'sh', '-c',
    'gzip -c "$1" > "$2"',
    'sh', '@INPUT@', '@OUTPUT@',
  ],
  install: true,
  install_dir: get_option('mandir') / 'man1',
)
