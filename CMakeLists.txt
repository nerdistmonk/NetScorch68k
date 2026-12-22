# NetScorch: the June 1998 Netscape client source, built for 68k Mac OS with
# the Retro68 GCC toolchain.
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake \
#         -B build . && make -C build
cmake_minimum_required(VERSION 3.9)
project(NetScorch C CXX)

set(S ${CMAKE_CURRENT_SOURCE_DIR})
set(FE ${S}/cmd/macfe68k)

# GCC bug (m68k, seen in 16.1): with auto-increment it can emit
# "move.b (a4)+,0(a0,a4.l)", where the CPU uses the already bumped a4 in the
# destination. It broke zlib's inflate_fast, corrupting large PNGs.
add_compile_options(-fno-auto-inc-dec)

# Every file builds warning-free with these. ANALYZE=ON adds GCC's static
# analyzer; it makes the build about four times slower, so it's opt-in, but
# it must be clean too.
set(WARN -Wall -Wextra -Wshadow -Wduplicated-cond -Wduplicated-branches -Wlogical-op)
option(ANALYZE "Build with -fanalyzer" OFF)
# The analyzer's default budget (8 states per program point) makes it drop
# stores into heap structures and report false leaks; 64 tracks them.
if(ANALYZE)
	list(APPEND WARN -fanalyzer --param=analyzer-max-enodes-per-program-point=64)
endif()

# The 1998 code was written for CodeWarrior: __option() is faked (the two
# options jri_md.h insists on are on, the rest off), __declspec is dropped,
# dprintf clashes with POSIX, and gnu89 avoids C23 keywords (bool). Assertion
# messages name files relative to the repo. Messages name the product from
# cmd/macfe68k/xp_brand.h. -O2 roughly halves CPU time on a 68030; the old code
# type-puns freely, so strict aliasing is off.
set(OLDC -m68020 -msoft-float -O2 -fno-strict-aliasing ${WARN} -std=gnu89 -DXP_MAC -DDEBUG -DFEATURE_CUSTOM_BRAND -fmacro-prefix-map=${S}/=
	"-D__option(x)=__option_##x" -D__option_enumsalwaysint=1 -D__option_fourbyteints=1
	-D__option_bool=0 "-D__declspec(x)=" -Ddprintf=moz_dprintf "SHELL:-include time.h")

set(INC ${FE} ${FE}/compat ${S}/include ${S}/lib/mac/NSStdLib/include
	${S}/lib/mac/MacMemoryAllocator/include ${S}/lib/mac/MacMemoryAllocator/src
	${S}/sun-java/stubs/include ${S}/jpeg ${S}/js/src ${S}/js/jsj ${S}/dbm/include
	${S}/nsprpub/pr/include ${S}/nsprpub/pr/include/md ${S}/nsprpub/pr/include/private
	${S}/nsprpub/pr/include/obsolete ${S}/nsprpub/pr/src ${S}/nsprpub/pr/src/md/mac
	${S}/nsprpub/lib/ds ${S}/nsprpub/lib/libc/include ${S}/nsprpub/lib/msgc/include
	${S}/cmd/macfe/include ${S}/cmd/macfe/utility
	${S}/lib/layout ${S}/lib/libparse ${S}/lib/libstyle ${S}/lib/libmocha
	${S}/lib/htmldlgs ${S}/lib/liblayer/include ${S}/lib/liblayer/src
	${S}/modules/libimg/public ${S}/modules/libimg/src ${S}/modules/libpref/public
	${S}/modules/libpref/src ${S}/modules/libutil/public ${S}/modules/libhook/public
	${S}/modules/libfont/src ${S}/modules/libfont/jmcgen/include ${S}/modules/rdf/include
	${S}/modules/security/freenav
	${S}/network/main ${S}/network/cache ${S}/network/cnvts ${S}/network/client
	${S}/network/protocol/http ${S}/network/protocol/file ${S}/network/protocol/gopher ${S}/network/protocol/ftp
	${S}/modules/zlib ${S}/network/ssl)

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

# zlib 1.3.1, unmodified, inflate side only (gzip/deflate pages, cvunzip.c).
# Modern code, so it's built with warnings on and optimised, unlike the rest.
file(GLOB ZLIB_SRC ${S}/modules/zlib/*.c)
add_library(zlib STATIC ${ZLIB_SRC})
target_compile_options(zlib PRIVATE -m68020 -msoft-float -O2 ${WARN})

# libpng, read side only (see modules/libpng/VENDOR.txt), for PNG images.
file(GLOB LIBPNG_SRC ${S}/modules/libpng/*.c)
add_library(png STATIC ${LIBPNG_SRC})
target_include_directories(png PUBLIC ${S}/modules/libpng PRIVATE ${S}/modules/zlib)
target_compile_options(png PRIVATE -m68020 -msoft-float -O2 ${WARN})

# BearSSL (TLS 1.2), see modules/bearssl/VENDOR.txt. Not position-independent:
# 68k PIC calls are PC-relative and break between code segments. No clock:
# Retro68's time() is the Mac's local time, not UTC, so the glue sets each
# check's time from the clock and the Map control panel's offset; without
# it, certificate checks fail (BR_ERR_X509_TIME_UNKNOWN).
file(GLOB_RECURSE BEARSSL_SRC ${S}/modules/bearssl/src/*.c)
add_library(bearssl STATIC ${BEARSSL_SRC})
target_include_directories(bearssl PUBLIC ${S}/modules/bearssl/inc PRIVATE ${S}/modules/bearssl/src)
target_compile_options(bearssl PRIVATE -m68020 -msoft-float -O2 -std=gnu99 ${WARN})
target_compile_definitions(bearssl PRIVATE BR_USE_UNIX_TIME=0)

# The browser engine: parser, layout, style, network, images, prefs. There
# is no JavaScript: js/src, lib/libmocha and modules/libhook aren't built,
# and nojs.c and mknojs.c stand in for what the rest of the engine called.
set(ENGINE_DIRS cmd/stubfe dbm/src jpeg lib/htmldlgs lib/layout lib/libi18n
	lib/liblayer/src lib/libmisc lib/libparse lib/libstyle
	lib/mac/Misc lib/xp modules/libimg/src modules/libpref/src
	modules/libutil/src modules/security/freenav network/cache network/cnvts
	network/main network/protocol/file network/protocol/gopher network/protocol/ftp network/protocol/http)
set(ENGINE_SRC)
foreach(d ${ENGINE_DIRS})
	file(GLOB F ${S}/${d}/*.c)
	list(APPEND ENGINE_SRC ${F})
endforeach()
# Netscape's 1998 site crawler, the LDAP address-book prefs, the 2.0
# hotlist (superseded by bkmks.c), the about:document page-info
# writer, the mail-compose word wrapper and the SSL status strings:
# nothing calls them.
list(FILTER ENGINE_SRC EXCLUDE REGEX "/network/main/(crawler|pagescan|robotxt|htmparse)\\.c$")
list(FILTER ENGINE_SRC EXCLUDE REGEX "/lib/libmisc/(dirprefs|hotlist|bkmutils)\\.c$")
list(FILTER ENGINE_SRC EXCLUDE REGEX "/lib/layout/layinfo\\.c$")
list(FILTER ENGINE_SRC EXCLUDE REGEX "/lib/xp/(xp_wrap|xp_sec)\\.c$")
# Proxy auto-config and cookie filter scripts, which need JavaScript.
list(FILTER ENGINE_SRC EXCLUDE REGEX "/network/main/(jscookie|mkautocf|jsautocf)\\.c$")
add_library(engine STATIC ${ENGINE_SRC}
	${FE}/fe68k.c ${FE}/fedlgs68k.c ${FE}/fetimer68k.c ${FE}/malloc68k.c ${FE}/nojs.c
	${FE}/posix68k.c ${FE}/prefs68k.c ${FE}/psimgcb68k.c ${FE}/qdfe.c ${FE}/rand68k.c ${FE}/trust68k.c ${FE}/qdimg.c ${FE}/stubfe_extra.c
	${FE}/xpfile68k.c ${FE}/xpstr68k.c
	${S}/network/ssl/tlsio.c ${S}/network/ssl/tlspage.c
	${S}/network/ssl/tlsrand.c ${S}/network/ssl/tlsroots.c
	${S}/network/ssl/tlstrust.c)
target_include_directories(engine PRIVATE ${INC})
target_link_libraries(engine PRIVATE bearssl png)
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
# unicode.r includes libi18n's conversion tables and csid.h.
list(APPEND REZ_INCLUDE_PATH ${S}/lib/libi18n/unicode/ufrmtbl
	${S}/lib/libi18n/unicode/utotbl ${S}/include)
add_application(NetScorch ${FE}/browser.c ${FE}/bookmarks.c ${FE}/download.c
	${FE}/dlname.c ${FE}/prefsdlg.c ${FE}/helpersdlg.c ${FE}/browser.r ${FE}/prefsdlg.r
	${FE}/size.r
	${FE}/bundle.r ${FE}/imgicons.r ${FE}/toolbar.r ${FE}/unicode.r
	${CMAKE_CURRENT_BINARY_DIR}/prefjs.r
	${FE}/linkstubs.c ${FE}/otglue.c CREATOR NSRC)
# Every resource's data must start at an even offset in the fork, or the
# Finder won't launch the app (error -192). Rez doesn't pad resource data, so
# rsrcpad, built with the host's gcc, pads the linker's odd-length resources
# before Rez packs them, and checks the finished app (see rsrcpad.c).
find_program(HOST_CC NAMES gcc cc NO_CMAKE_FIND_ROOT_PATH)
if(NOT HOST_CC)
	message(FATAL_ERROR "A host C compiler (gcc) is needed to build rsrcpad")
endif()
set(RSRCPAD ${CMAKE_CURRENT_BINARY_DIR}/rsrcpad)
add_custom_command(OUTPUT ${RSRCPAD}
	COMMAND ${HOST_CC} -O2 ${WARN} -o ${RSRCPAD} ${FE}/rsrcpad.c
	DEPENDS ${FE}/rsrcpad.c)
add_custom_target(rsrcpad_tool DEPENDS ${RSRCPAD})
add_dependencies(NetScorch rsrcpad_tool)
add_custom_command(TARGET NetScorch POST_BUILD
	COMMAND ${RSRCPAD} NetScorch.code.bin
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
# Rez packs the .r files' resources unpadded too (FREF is 7 bytes), so the
# finished app is padded again. Rez can't set Finder flags; the Finder only
# reads bundle.r's BNDL if the app has the bundle bit.
add_custom_command(TARGET NetScorch_APPL POST_BUILD
	COMMAND ${RSRCPAD} NetScorch.bin
	COMMAND ${RSRCPAD} --bundle NetScorch.bin
	COMMAND ${RSRCPAD} --check NetScorch.bin
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
target_include_directories(NetScorch PRIVATE ${INC})
target_compile_options(NetScorch PRIVATE ${OLDC} "SHELL:-include ${FE}/compat/prefix68k.h")
target_compile_definitions(NetScorch PRIVATE REAL_OT OT_NO_ERRNO)
target_link_libraries(NetScorch -Wl,--whole-archive engine nspr -Wl,--no-whole-archive
	png zlib OpenTptInet OpenTransport OpenTransportApp m)
# posix68k.c's _open_r replaces Retro68's, which shares an object with the
# other file calls and so can't be overridden by defining it.
target_link_options(NetScorch PRIVATE -Wl,--wrap=_open_r)
