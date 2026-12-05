project(
    'zlib',
    'c',
    version: '1.4',
    default_options: ['default_library=both'],
)

zlib_sources = files(
    'adler32.c',
    'compress.c',
    'crc32.c',
    'deflate.c',
    'gzclose.c',
    'gzlib.c',
    'gzread.c',
    'gzwrite.c',
    'infback.c',
    'inffast.c',
    'inflate.c',
    'inftrees.c',
    'trees.c',
    'uncompr.c',
    'zutil.c',
)

zconf_h = configure_file(
    input: 'zconf.h.in',
    output: 'zconf.h',
    copy: true,
)

zlib_includes = include_directories('.')

zlib_lib = both_libraries(
    'z',
    zlib_sources,
    include_directories: zlib_includes,
    install: true,
    version: '1.4',
)

install_headers('zlib.h', 'zconf.h')

zlib_dependency = declare_dependency(
    link_with: zlib_lib,
    include_directories: zlib_includes,
)
