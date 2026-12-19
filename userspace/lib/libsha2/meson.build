libsha2_includes = include_directories('include')

libsha2_sources = files(
  'src/sha256.c',
  'src/sha512.c',
)

libsha2 = shared_library(
    'sha2',
    libsha2_sources,
    include_directories: libsha2_includes,
    version: '1.0.0',
    soversion: '1',
    install: true,
    install_dir: get_option('libdir'),
)

install_headers(
  'include/sha2.h',
  install_dir: get_option('includedir'),
)

libsha2_dependency = declare_dependency(
  link_with: libsha2,
  include_directories: libsha2_includes,
)
