sh_sources = files(
  'builtins.c',
  'execute.c',
  'history.c',
  'interactive.c',
  'sh.c',
  'tokenizer.c',
)

sh_exe = executable(
  'sh',
  sh_sources,
  install: true,
  install_dir: get_option('bindir')
)

install_data(
  'sh.1',
  install_dir: get_option('mandir') / 'man1'
)
