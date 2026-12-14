# Link the Mozilla client layers (layout, parser, style, network, xp, image,
# JS, prefs, layers) for 68k; unresolved symbols are listed by the link step.
# cmake -DCMAKE_TOOLCHAIN_FILE=<toolchain>/m68k-apple-macos/cmake/retro68.toolchain.cmake \
#       -DTREE=<prepared tree> <this dir>
cmake_minimum_required(VERSION 3.9)
project(layouttest C CXX)
if(NOT MOZ)
	set(MOZ ${TREE})
endif()
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)

set(P ${TREE}/nsprpub/pr/src)
file(GLOB NSRC ${P}/md/mac/*.c ${P}/threads/*.c ${P}/io/*.c ${P}/memory/*.c ${P}/misc/*.c
	${P}/md/prosdep.c ${P}/malloc/*.c ${P}/linking/*.c ${P}/threads/combined/*.c
	${TREE}/nsprpub/lib/libc/src/*.c ${TREE}/nsprpub/lib/ds/*.c)
list(FILTER NSRC EXCLUDE REGEX "macsockclient|macdll")

set(MDIRS lib/layout lib/xp lib/libparse lib/libstyle lib/libmisc lib/libi18n lib/liblayer/src
	lib/libmocha lib/libpics lib/htmldlgs network/main network/cache network/cnvts
	network/protocol/http modules/security/freenav modules/libimg/src modules/libpref/src modules/libutil/src
	modules/libhook/src cmd/stubfe dbm/src)
set(MSRC)
foreach(d ${MDIRS})
	file(GLOB F ${MOZ}/${d}/*.c)
	list(APPEND MSRC ${F})
endforeach()
file(GLOB JPSRC ${TREE}/jpeg/jc*.c ${TREE}/jpeg/jd*.c ${TREE}/jpeg/jf*.c ${TREE}/jpeg/ji*.c
	${TREE}/jpeg/jq*.c ${TREE}/jpeg/jutils.c ${TREE}/jpeg/jerror.c ${TREE}/jpeg/jmemmgr.c
	${TREE}/jpeg/jmemnobs.c)
list(APPEND MSRC ${MOZ}/lib/mac/Misc/mactime.c )
file(GLOB JSSRC ${TREE}/js/src/js*.c ${TREE}/js/src/prmjtime.c)
list(FILTER JSSRC EXCLUDE REGEX "/js\\.c$|prcpucfg")
# Not usable: SHACK-only, resource generators, source bugs (typos, static/extern
# mismatches), PNG/LDAP/zlib and security/Marimba dependencies.
list(FILTER MSRC EXCLUDE REGEX "stubfe/main|stubfe/stubtime|cachedump|lib/xp/xp_stub|stubfe/stubplug|stubfe/stubimg|dbm/src/(memmove|mktemp|snprintf|strerror|nsres)|laybuiltin|xp_intl|mkalert|prefetch|miscinit|ipng|png_png|prefldap|cvextcon|cvmime|cvproxy|cvunzip|cvview|lm_jsd|lm_trggr|lm_taint")

set(NINC ${TREE}/include ${TREE}/nsprpub/pr/include ${TREE}/nsprpub/pr/include/md
	${TREE}/nsprpub/pr/include/private ${TREE}/nsprpub/pr/include/obsolete
	${TREE}/nsprpub/pr/src/md/mac ${TREE}/nsprpub/pr/src ${TREE}/nsprpub/lib/ds
	${TREE}/nsprpub/lib/libc/include ${TREE}/nsprpub/lib/msgc/include
	${TREE}/nsprpub/lib/macmem ${TREE}/nsstd ${TREE}/sun-java/stubs/include ${ROOT}/shims)
set(OLDC -m68020 -msoft-float -w -std=gnu89 -DXP_MAC -DDEBUG
	"-D__option(x)=__option_##x" -D__option_enumsalwaysint=1 -D__option_fourbyteints=1
	-D__option_bool=0 "-D__declspec(x)=" -Ddprintf=moz_dprintf)

add_library(nsprlib STATIC ${ROOT}/shims/nsprglue.c ${ROOT}/shims/nsprtoolbox.c ${NSRC})
target_include_directories(nsprlib PRIVATE ${NINC})
target_compile_options(nsprlib PRIVATE ${OLDC} "SHELL:-include time.h" -DMAC_NSPR_STANDALONE)
set_source_files_properties(${P}/md/mac/macio.c ${P}/md/mac/mactime.c ${P}/md/mac/mdmac.c
	${P}/md/mac/macthr.c ${P}/md/mac/macsockotpt.c PROPERTIES COMPILE_FLAGS "-include ${ROOT}/shims/nsprmac.h")

set(MINC ${MOZ}/include ${TREE}/include ${TREE}/nsprpub/pr/include ${TREE}/nsprpub/pr/include/md
	${TREE}/nsprpub/pr/include/private ${TREE}/nsprpub/lib/ds ${TREE}/nsprpub/lib/libc/include
	${TREE}/nsstd ${TREE}/js/src ${TREE}/jpeg ${TREE}/sun-java/include ${TREE}/sun-java/stubs/include
	${ROOT}/shims ${TREE}/nsprpub/pr/include/obsolete ${MOZ}/modules/security/freenav
	${MOZ}/lib/mac/MacMemoryAllocator/src ${TREE}/nsprpub/pr/src/md/mac
	${MOZ}/lib/mac/MacMemoryAllocator/include ${MOZ}/modules/libutil/public
	${MOZ}/modules/libimg/public ${MOZ}/lib/liblayer/include ${MOZ}/lib/libparse ${MOZ}/lib/libstyle
	${MOZ}/modules/libpref/public ${MOZ}/modules/rdf/include ${MOZ}/network/protocol/http
	${MOZ}/network/cnvts ${MOZ}/lib/layout ${MOZ}/lib/libmocha ${MOZ}/network/cache
	${MOZ}/network/main ${MOZ}/modules/libimg/src ${MOZ}/modules/libhook/public
	${MOZ}/network/client ${MOZ}/cmd/macfe/utility ${MOZ}/cmd/macfe/include
	${MOZ}/modules/libfont/src ${MOZ}/lib/htmldlgs ${MOZ}/modules/libfont/jmcgen/include
	${MOZ}/network/protocol/file ${MOZ}/dbm/include ${MOZ}/modules/libpref/src ${MOZ}/lib/liblayer/src ${MOZ}/lib/libpics ${MOZ}/js/jsj)

add_library(mozlib STATIC ${MSRC} ${JSSRC} ${JPSRC} ${ROOT}/shims/stubfe_extra.c ${ROOT}/shims/xpfile68k.c ${ROOT}/shims/mochastubs.c ${ROOT}/shims/fe68k.c ${ROOT}/shims/qdimg.c ${ROOT}/shims/qdfe.c ${ROOT}/shims/psimgcb68k.c ${ROOT}/shims/fetimer68k.c)
target_include_directories(mozlib PRIVATE ${MINC})
target_compile_options(mozlib PRIVATE ${OLDC} "SHELL:-include time.h" "SHELL:-include ${ROOT}/shims/mozprefix.h")
set_source_files_properties(${MOZ}/cmd/stubfe/stubctxt.c PROPERTIES COMPILE_FLAGS "-include ${ROOT}/shims/stubfe_extra.h")
# mactime.c uses Toolbox types that CodeWarrior's precompiled headers provided.
set_source_files_properties(${MOZ}/lib/mac/Misc/mactime.c PROPERTIES COMPILE_FLAGS "-include OSUtils.h -include DateTimeUtils.h -include ToolUtils.h -DMaclocaltime=MozMaclocaltime")

add_application(layouttest CONSOLE render.c size.r stubs.c ${ROOT}/shims/linkstubs.c)
target_include_directories(layouttest PRIVATE ${MINC})
target_compile_options(layouttest PRIVATE ${OLDC} "SHELL:-include time.h" "SHELL:-include ${ROOT}/shims/mozprefix.h")
# Pull in every object so the link reports everything the client layers still need.
target_link_libraries(layouttest -Wl,--whole-archive mozlib nsprlib -Wl,--no-whole-archive)

# fetchtest: GET http://10.0.2.2:8000/ over NSPR sockets and lay out the page
# (serve tests/layout/www on the host, port 8000). Needs the real OT libraries.
add_application(fetchtest CONSOLE fetch.c size.r stubs.c ${ROOT}/shims/linkstubs.c ${ROOT}/shims/otglue.c)
target_include_directories(fetchtest PRIVATE ${MINC})
target_compile_options(fetchtest PRIVATE ${OLDC} "SHELL:-include time.h" "SHELL:-include ${ROOT}/shims/mozprefix.h")
target_compile_definitions(fetchtest PRIVATE REAL_OT OT_NO_ERRNO)
target_link_libraries(fetchtest -Wl,--whole-archive mozlib nsprlib -Wl,--no-whole-archive OpenTptInet OpenTransport OpenTransportApp)
