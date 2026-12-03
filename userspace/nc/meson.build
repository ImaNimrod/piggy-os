netcat_exe = executable(
  'nc',
  'nc.c',
  install: true,
  install_dir: get_option('bindir')
)

install_data(
  'nc.1',
  install_dir: get_option('mandir') / 'man1'
)
