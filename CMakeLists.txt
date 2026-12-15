# NetScorch: the June 1998 Netscape client source, built for 68k Mac OS with
# the Retro68 GCC toolchain.
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake \
#         -B build . && make -C build
cmake_minimum_required(VERSION 3.9)
project(NetScorch C CXX)

set(S ${CMAKE_CURRENT_SOURCE_DIR})
set(FE ${S}/cmd/macfe68k)

# The 1998 code was written for CodeWarrior: __option() is faked (the two
# options jri_md.h insists on are on, the rest off), __declspec is dropped,
# dprintf clashes with POSIX, and gnu89 avoids C23 keywords (bool). Assertion
# messages name files relative to the repo.
set(OLDC -m68020 -msoft-float -w -std=gnu89 -DXP_MAC -DDEBUG -fmacro-prefix-map=${S}/=
	"-D__option(x)=__option_##x" -D__option_enumsalwaysint=1 -D__option_fourbyteints=1
	-D__option_bool=0 "-D__declspec(x)=" -Ddprintf=moz_dprintf "SHELL:-include time.h")

set(INC ${FE} ${FE}/compat ${S}/include ${S}/lib/mac/NSStdLib/include
	${S}/lib/mac/MacMemoryAllocator/include ${S}/lib/mac/MacMemoryAllocator/src
	${S}/sun-java/stubs/include ${S}/jpeg ${S}/js/src ${S}/js/jsj ${S}/dbm/include
	${S}/nsprpub/pr/include ${S}/nsprpub/pr/include/md ${S}/nsprpub/pr/include/private
	${S}/nsprpub/pr/include/obsolete ${S}/nsprpub/pr/src ${S}/nsprpub/pr/src/md/mac
	${S}/nsprpub/lib/ds ${S}/nsprpub/lib/libc/include ${S}/nsprpub/lib/msgc/include
	${S}/cmd/macfe/include ${S}/cmd/macfe/utility
	${S}/lib/layout ${S}/lib/libparse ${S}/lib/libstyle ${S}/lib/libmocha ${S}/lib/libpics
	${S}/lib/htmldlgs ${S}/lib/liblayer/include ${S}/lib/liblayer/src
	${S}/modules/libimg/public ${S}/modules/libimg/src ${S}/modules/libpref/public
	${S}/modules/libpref/src ${S}/modules/libutil/public ${S}/modules/libhook/public
	${S}/modules/libfont/src ${S}/modules/libfont/jmcgen/include ${S}/modules/rdf/include
	${S}/modules/security/freenav
	${S}/network/main ${S}/network/cache ${S}/network/cnvts ${S}/network/client
	${S}/network/protocol/http ${S}/network/protocol/file)

# NSPR, the portable runtime (threads, sockets over Open Transport, files).
set(P ${S}/nsprpub/pr/src)
file(GLOB NSPR_SRC ${P}/md/*.c ${P}/md/mac/*.c ${P}/threads/*.c ${P}/threads/combined/*.c
	${P}/io/*.c ${P}/memory/*.c ${P}/misc/*.c ${P}/malloc/*.c ${P}/linking/*.c
	${S}/nsprpub/lib/libc/src/*.c ${S}/nsprpub/lib/ds/*.c)
add_library(nspr STATIC ${NSPR_SRC} ${FE}/nsprglue.c ${FE}/nsprtoolbox.c)
target_include_directories(nspr PRIVATE ${INC})
target_compile_options(nspr PRIVATE ${OLDC} -DMAC_NSPR_STANDALONE)
set_source_files_properties(${P}/md/mac/macio.c ${P}/md/mac/mactime.c ${P}/md/mac/mdmac.c
	${P}/md/mac/macthr.c ${P}/md/mac/macsockotpt.c
	PROPERTIES COMPILE_FLAGS "-include ${FE}/nsprmac.h")

# The browser engine: parser, layout, style, network, images, JavaScript, prefs.
set(ENGINE_DIRS cmd/stubfe dbm/src jpeg js/src lib/htmldlgs lib/layout lib/libi18n
	lib/liblayer/src lib/libmisc lib/libmocha lib/libparse lib/libpics lib/libstyle
	lib/mac/Misc lib/xp modules/libhook/src modules/libimg/src modules/libpref/src
	modules/libutil/src modules/security/freenav network/cache network/cnvts
	network/main network/protocol/http)
set(ENGINE_SRC)
foreach(d ${ENGINE_DIRS})
	file(GLOB F ${S}/${d}/*.c)
	list(APPEND ENGINE_SRC ${F})
endforeach()
add_library(engine STATIC ${ENGINE_SRC}
	${FE}/fe68k.c ${FE}/fedlgs68k.c ${FE}/fetimer68k.c ${FE}/malloc68k.c ${FE}/mochastubs.c
	${FE}/posix68k.c ${FE}/prefs68k.c ${FE}/psimgcb68k.c ${FE}/qdfe.c ${FE}/qdimg.c ${FE}/stubfe_extra.c
	${FE}/xpfile68k.c ${FE}/xpstr68k.c)
target_include_directories(engine PRIVATE ${INC})
target_compile_options(engine PRIVATE ${OLDC} "SHELL:-include ${FE}/compat/prefix68k.h")
set_source_files_properties(${S}/cmd/stubfe/stubctxt.c
	PROPERTIES COMPILE_FLAGS "-include ${FE}/stubfe_extra.h")
# mactime.c uses Toolbox types that CodeWarrior's precompiled headers provided.
set_source_files_properties(${S}/lib/mac/Misc/mactime.c PROPERTIES COMPILE_FLAGS
	"-include OSUtils.h -include DateTimeUtils.h -include ToolUtils.h -DMaclocaltime=MozMaclocaltime")

# The application. Its start page is http://10.0.2.2:8000/, the host as seen
# from Basilisk68k's slirp network; serve claude/testpages/ there.
# The default preference scripts, as 'TEXT' resources (see prefs68k.c).
set(PREFSRC ${S}/modules/libpref/src)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/prefjs.r
	COMMAND ${CMAKE_COMMAND} -DSRC=${PREFSRC} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/prefjs.r
		-P ${FE}/prefjs.cmake
	DEPENDS ${FE}/prefjs.cmake ${PREFSRC}/initpref.js ${PREFSRC}/init/all.js
		${PREFSRC}/init/security.js
		${PREFSRC}/init/configr.js ${PREFSRC}/mac/macprefsNav.js)
add_application(NetScorch ${FE}/browser.c ${FE}/browser.r ${FE}/size.r
	${CMAKE_CURRENT_BINARY_DIR}/prefjs.r ${FE}/linkstubs.c ${FE}/otglue.c)
add_custom_command(TARGET NetScorch_APPL POST_BUILD
	COMMAND ${CMAKE_COMMAND} -DREZ=${REZ} -DNAME=NetScorch -P ${FE}/evenmap.cmake
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
target_include_directories(NetScorch PRIVATE ${INC})
target_compile_options(NetScorch PRIVATE ${OLDC} "SHELL:-include ${FE}/compat/prefix68k.h")
target_compile_definitions(NetScorch PRIVATE REAL_OT OT_NO_ERRNO)
target_link_libraries(NetScorch -Wl,--whole-archive engine nspr -Wl,--no-whole-archive
	OpenTptInet OpenTransport OpenTransportApp m)
# posix68k.c's _open_r replaces Retro68's, which shares an object with the
# other file calls and so can't be overridden by defining it.
target_link_options(NetScorch PRIVATE -Wl,--wrap=_open_r)
