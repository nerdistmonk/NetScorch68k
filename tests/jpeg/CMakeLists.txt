# Decode a tiny embedded JPEG with the Mozilla libjpeg on 68k.
# cmake -DCMAKE_TOOLCHAIN_FILE=<toolchain>/m68k-apple-macos/cmake/retro68.toolchain.cmake \
#       -DTREE=<prepared tree> <this dir>
cmake_minimum_required(VERSION 3.9)
project(jpegtest C CXX)
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
file(GLOB JSRC ${TREE}/jpeg/jc*.c ${TREE}/jpeg/jd*.c ${TREE}/jpeg/jf*.c ${TREE}/jpeg/ji*.c
	${TREE}/jpeg/jq*.c ${TREE}/jpeg/jutils.c ${TREE}/jpeg/jerror.c ${TREE}/jpeg/jmemmgr.c
	${TREE}/jpeg/jmemnobs.c)
list(FILTER JSRC EXCLUDE REGEX "jmemdos|jmemname|jmemmac|jmemansi|jcexample")
add_application(jpegtest CONSOLE test.c ${JSRC})
target_include_directories(jpegtest PRIVATE ${ROOT}/shims ${TREE}/jpeg ${TREE}/include
	${TREE}/nsstd ${TREE}/sun-java/stubs/include ${TREE}/nsprpub/pr/include
	${TREE}/nsprpub/pr/include/md ${TREE}/nsprpub/pr/include/obsolete
	${TREE}/nsprpub/pr/include/private ${TREE}/nsprpub/pr/src/md/mac)
target_compile_options(jpegtest PRIVATE -m68020 -w -std=gnu89 -include time.h
	"-D__option(x)=__option_##x" -D__option_enumsalwaysint=1 -D__option_fourbyteints=1
	-D__option_bool=0 "-D__declspec(x)=" -Ddprintf=moz_dprintf)
