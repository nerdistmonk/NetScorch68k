# NSPR TCP socket through macsockotpt.c and real Open Transport.
# cmake -DCMAKE_TOOLCHAIN_FILE=<toolchain>/m68k-apple-macos/cmake/retro68.toolchain.cmake \
#       -DTREE=<prepared tree> <this dir>
cmake_minimum_required(VERSION 3.9)
project(nsprsock C CXX)
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
set(P ${TREE}/nsprpub/pr/src)
file(GLOB NSRC ${P}/md/mac/*.c ${P}/threads/*.c ${P}/io/*.c ${P}/memory/*.c ${P}/misc/*.c
	${P}/md/prosdep.c ${P}/malloc/*.c ${P}/linking/*.c ${P}/threads/combined/*.c
	${TREE}/nsprpub/lib/libc/src/*.c)
list(FILTER NSRC EXCLUDE REGEX "macsockclient|macdll")
add_application(nsprsock CONSOLE test.c ${ROOT}/shims/nsprglue.c ${ROOT}/shims/linkstubs.c ${ROOT}/shims/nsprtoolbox.c ${NSRC})
target_include_directories(nsprsock PRIVATE ${ROOT}/shims ${TREE}/include ${TREE}/nsstd
	${TREE}/sun-java/stubs/include ${TREE}/nsprpub/pr/include ${TREE}/nsprpub/pr/include/md
	${TREE}/nsprpub/pr/include/private ${TREE}/nsprpub/pr/include/obsolete
	${TREE}/nsprpub/pr/src/md/mac ${TREE}/nsprpub/pr/src ${TREE}/nsprpub/lib/ds
	${TREE}/nsprpub/lib/libc/include ${TREE}/nsprpub/lib/msgc/include
	${TREE}/nsprpub/lib/macmem)
target_compile_options(nsprsock PRIVATE -m68020 -msoft-float -DREAL_OT -DOT_NO_ERRNO -w -std=gnu89 "SHELL:-include time.h" -DXP_MAC -DDEBUG -DMAC_NSPR_STANDALONE
	"-D__option(x)=__option_##x" -D__option_enumsalwaysint=1 -D__option_fourbyteints=1
	-D__option_bool=0 "-D__declspec(x)=" -Ddprintf=moz_dprintf)
target_link_libraries(nsprsock OpenTptInet OpenTransport OpenTransportApp)
target_sources(nsprsock PRIVATE ${ROOT}/shims/otglue.c)
# A few Toolbox/NSPR extras are link-only stubs (linkstubs.c)
# Toolbox prototypes (pascal + inline traps) that NSPR's Mac layer relied on
# CodeWarrior's implicit includes for; forcing them everywhere clashes with NSPR names.
set_source_files_properties(${P}/md/mac/macio.c ${P}/md/mac/macdll.c ${P}/md/mac/mactime.c
	${P}/md/mac/mdmac.c ${P}/md/mac/macthr.c ${P}/md/mac/macsockotpt.c PROPERTIES COMPILE_FLAGS "-include ${ROOT}/shims/nsprmac.h")
