# nethost: NetScorch's netlib built natively for Linux, to test HTTP,
# chunked, gzip/deflate and cache handling in seconds instead of booting the
# emulator. Fetches URLs with the same netlib sources and the same converter
# registration as the Mac build (cmd/macfe68k/browser.c), and writes what
# reaches FO_PRESENT to stdout. See claude/test.md, "Host harness".
#
#   cmake -B /tmp/nw/hostbuild claude/hosttest && make -C /tmp/nw/hostbuild
cmake_minimum_required(VERSION 3.9)
project(nethost C)

get_filename_component(S ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
set(H ${CMAKE_CURRENT_SOURCE_DIR})

set(WARN -Wall -Wextra -Wshadow -Wduplicated-cond -Wduplicated-branches -Wlogical-op)
option(ANALYZE "Build with -fanalyzer" OFF)
# nethost's sockets move a few bytes a call and often would block (prshim.c).
option(STRESS "Build nethost with short reads and blocked writes" OFF)
# The analyzer's default budget (8 states per program point) makes it drop
# stores into heap structures and report false leaks; 64 tracks them.
if(ANALYZE)
	list(APPEND WARN -fanalyzer --param=analyzer-max-enodes-per-program-point=64)
endif()

# The 1998 code built as in the Mac build (gnu89, the same warnings, CodeWarrior
# spellings faked), but as XP_UNIX on 64-bit Linux: prcpucfg.h is NSPR's
# 64-bit little-endian DEC Alpha config, which matches x86_64.
set(OLDC ${WARN} -std=gnu89 -DXP_UNIX -DLINUX -DDEBUG -DFEATURE_CUSTOM_BRAND
	-fmacro-prefix-map=${S}/= -Ddprintf=moz_dprintf -fno-strict-aliasing
	"SHELL:-include ${H}/include/hostprefix.h")
set(INC ${H}/include ${S}/cmd/macfe68k ${S}/include
	${S}/nsprpub/pr/include ${S}/nsprpub/pr/include/obsolete
	${S}/nsprpub/lib/ds ${S}/nsprpub/lib/libc/include ${S}/nsprpub/lib/msgc/include
	${S}/network/main ${S}/network/cache ${S}/network/cnvts ${S}/network/client
	${S}/network/protocol/http ${S}/network/protocol/file
	${S}/network/protocol/gopher ${S}/network/protocol/ftp ${S}/network/ssl
	${S}/network/protocol/hotline
	${S}/modules/zlib
	${S}/modules/libpref/public ${S}/modules/libutil/public ${S}/modules/libhook/public
	${S}/modules/libimg/public ${S}/modules/libfont/src ${S}/modules/libfont/jmcgen/include
	${S}/modules/rdf/include ${S}/modules/security/freenav ${S}/dbm/include
	${S}/sun-java/stubs/include ${S}/js/src ${S}/lib/layout ${S}/lib/libparse
	${S}/lib/libstyle ${S}/lib/liblayer/include
	${S}/lib/htmldlgs ${S}/lib/libi18n ${S}/jpeg)

set(NET_SRC)
foreach(d network/main network/cache network/cnvts network/protocol/http
		network/protocol/file network/protocol/gopher
		network/protocol/ftp network/protocol/hotline)
	file(GLOB F ${S}/${d}/*.c)
	list(APPEND NET_SRC ${F})
endforeach()
# TLS: the socket layer, the certificate error page, the random pool and
# the root certificates (not rootcheck.c, which is mkroots.sh's).
list(APPEND NET_SRC ${S}/network/ssl/tlsio.c ${S}/network/ssl/tlspage.c
	${S}/network/ssl/tlsrand.c ${S}/network/ssl/tlsroots.c
	${S}/network/ssl/tlstrust.c)
# mkinit.c is the Unix front end's converter setup; nethost.c does the Mac
# one instead.
list(REMOVE_ITEM NET_SRC ${S}/network/main/mkinit.c)
file(GLOB DS_SRC ${S}/nsprpub/lib/ds/*.c ${S}/nsprpub/lib/libc/src/*.c)
# plevent.c needs NSPR internals (event queues); netlib doesn't use it.
list(REMOVE_ITEM DS_SRC ${S}/nsprpub/lib/ds/plevent.c)
file(GLOB DBM_SRC ${S}/dbm/src/*.c)
# The portable parts of what the Mac build links netlib with.
set(XP_SRC ${S}/lib/xp/allxpstr.c ${S}/lib/xp/xp_str.c ${S}/lib/xp/xp_list.c
	${S}/lib/xp/xp_hash.c ${S}/lib/xp/xp_reg.c ${S}/lib/xp/xp_md5.c
	${S}/lib/xp/xp_time.c ${S}/lib/xp/xp_cntxt.c ${S}/lib/xp/xp_file.c
	${S}/lib/xp/xplocale.c ${S}/nsprpub/pr/src/io/prprf.c
	${S}/nsprpub/pr/src/misc/prtime.c ${S}/lib/libi18n/acptlang.c
	${S}/cmd/macfe68k/xpstr68k.c ${S}/cmd/macfe68k/stubfe_extra.c
	${S}/cmd/stubfe/stubctxt.c ${S}/cmd/stubfe/stubenc.c
	${S}/cmd/stubfe/stubloc.c ${S}/modules/security/freenav/navstubs.c)

add_library(netold STATIC ${NET_SRC} ${DS_SRC} ${DBM_SRC} ${XP_SRC})
target_include_directories(netold PRIVATE ${INC})
target_compile_options(netold PRIVATE ${OLDC})
target_link_libraries(netold PUBLIC hostbearssl)
set_source_files_properties(${S}/cmd/stubfe/stubctxt.c
	PROPERTIES COMPILE_FLAGS "-include ${S}/cmd/macfe68k/stubfe_extra.h")
# x86_64's va_list is an array, which prprf.c copies right under MKLINUX.
set_source_files_properties(${S}/nsprpub/pr/src/io/prprf.c
	PROPERTIES COMPILE_DEFINITIONS MKLINUX)
# OSF1V4 only picks localtime_r, rather than localtime under an NSPR lock.
set_source_files_properties(${S}/nsprpub/pr/src/misc/prtime.c
	PROPERTIES COMPILE_DEFINITIONS OSF1V4)

file(GLOB ZLIB_SRC ${S}/modules/zlib/*.c)
add_library(hostzlib STATIC ${ZLIB_SRC})
target_compile_options(hostzlib PRIVATE -O2 ${WARN})

# BearSSL with the code paths it picks on 68k, so the harness tests what the
# Mac runs: no 64-bit, 128-bit multiply, AES-NI, SSE2 or RDRAND code, and no
# unaligned word reads (undefined in C; UBSan stops on them). The 64-bit
# P-256 code would also take the analyzer hours. As on the Mac, it has no
# random source of its own (all randomness comes from tlsrand.c) and no
# clock (certificate dates are checked against the time the glue sets).
file(GLOB_RECURSE BEARSSL_SRC ${S}/modules/bearssl/src/*.c)
add_library(hostbearssl STATIC ${BEARSSL_SRC})
target_include_directories(hostbearssl PUBLIC ${S}/modules/bearssl/inc
	PRIVATE ${S}/modules/bearssl/src)
target_compile_options(hostbearssl PRIVATE -O2 -std=gnu99 ${WARN})
target_compile_definitions(hostbearssl PRIVATE BR_64=0 BR_INT128=0 BR_UMUL128=0
	BR_AES_X86NI=0 BR_SSE2=0 BR_RDRAND=0 BR_LE_UNALIGNED=0
	BR_USE_URANDOM=0 BR_USE_GETENTROPY=0 BR_USE_UNIX_TIME=0)

# The harness's own code is modern and warning-free.
add_executable(nethost ${H}/nethost.c ${H}/prshim.c ${H}/stubs.c ${H}/unused.c
	${S}/cmd/macfe68k/dlname.c)
target_include_directories(nethost PRIVATE ${INC})
target_compile_options(nethost PRIVATE -std=gnu99 ${WARN} -DXP_UNIX -DLINUX
	-DDEBUG -fno-strict-aliasing
	-DNETHOST_PREFDIR="${S}/modules/libpref/src" "SHELL:-include ${H}/include/hostprefix.h")
if(STRESS)
	target_compile_definitions(nethost PRIVATE NETHOST_STRESS)
endif()
target_link_libraries(nethost -Wl,--start-group netold hostzlib -Wl,--end-group)

# csshost: the CSS parser and cascade (lib/libstyle/css1*.c) with the style
# stack they fill, run over csscases.txt.
file(GLOB CSS1_SRC ${S}/lib/libstyle/css1*.c)
add_library(cssold STATIC ${CSS1_SRC} ${S}/lib/libstyle/stystack.c
	${S}/lib/libstyle/stystruc.c ${S}/lib/xp/xp_rgb.c ${S}/lib/xp/xp_alloc.c)
target_include_directories(cssold PRIVATE ${INC})
target_compile_options(cssold PRIVATE ${OLDC})
add_executable(csshost ${H}/csshost.c ${H}/prshim.c)
target_include_directories(csshost PRIVATE ${INC})
target_compile_options(csshost PRIVATE -std=gnu99 ${WARN} -DXP_UNIX -DLINUX
	-DDEBUG -fno-strict-aliasing "SHELL:-include ${H}/include/hostprefix.h")
target_link_libraries(csshost cssold netold)

# randhost: the random pool for TLS (network/ssl/tlsrand.c) and its seed
# file, with the real XP_File layer.
add_executable(randhost ${H}/randhost.c ${H}/prshim.c ${H}/stubs.c ${H}/unused.c)
target_include_directories(randhost PRIVATE ${INC})
target_compile_options(randhost PRIVATE -std=gnu99 ${WARN} -DXP_UNIX -DLINUX
	-DDEBUG -fno-strict-aliasing
	-DNETHOST_PREFDIR="${S}/modules/libpref/src" "SHELL:-include ${H}/include/hostprefix.h")
target_link_libraries(randhost -Wl,--start-group netold hostzlib -Wl,--end-group)

# charhost: page text to Mac Roman and back (lib/libi18n/macroman.c), built
# as the Mac build builds it.
add_executable(charhost ${H}/charhost.c ${S}/lib/libi18n/macroman.c)
target_include_directories(charhost PRIVATE ${S}/lib/libi18n)
target_compile_options(charhost PRIVATE ${WARN} -std=gnu89)
set_source_files_properties(${H}/charhost.c PROPERTIES COMPILE_OPTIONS -std=gnu99)

# markshost: the bookmarks file (cmd/macfe68k/bookmarks.c).
add_executable(markshost ${H}/markshost.c ${S}/cmd/macfe68k/bookmarks.c)
target_include_directories(markshost PRIVATE ${S}/cmd/macfe68k)
target_compile_options(markshost PRIVATE ${WARN} -std=gnu99)

# pnghost: PNG decoding (modules/libimg/src/ipng.c over libpng, built as the
# Mac build builds them), with the rest of libimg stood in for.
file(GLOB LIBPNG_SRC ${S}/modules/libpng/*.c)
add_library(hostpng STATIC ${LIBPNG_SRC})
target_include_directories(hostpng PUBLIC ${S}/modules/libpng PRIVATE ${S}/modules/zlib)
target_compile_options(hostpng PRIVATE -O2 ${WARN})
add_executable(pnghost ${H}/pnghost.c ${S}/modules/libimg/src/ipng.c)
target_include_directories(pnghost PRIVATE ${INC} ${S}/modules/libimg/src)
target_compile_options(pnghost PRIVATE ${OLDC})
target_link_libraries(pnghost hostpng hostzlib)

# parsehost: the HTML parser (lib/libparse).
file(GLOB PARSE_SRC ${S}/lib/libparse/pa_*.c)
add_executable(parsehost ${H}/parsehost.c ${H}/prshim.c ${H}/stubs.c ${H}/unused.c ${PARSE_SRC})
target_include_directories(parsehost PRIVATE ${INC})
target_compile_options(parsehost PRIVATE ${OLDC}
	-DPARSEHOST -DNETHOST_PREFDIR="${S}/modules/libpref/src")
target_link_libraries(parsehost -Wl,--start-group netold hostzlib -Wl,--end-group)

# gifhost: GIF decoding (modules/libimg/src/gif.c), likewise.
add_executable(gifhost ${H}/gifhost.c ${S}/modules/libimg/src/gif.c)
target_include_directories(gifhost PRIVATE ${INC} ${S}/modules/libimg/src ${S}/modules/zlib)
target_compile_options(gifhost PRIVATE ${OLDC})
target_link_libraries(gifhost hostzlib)
