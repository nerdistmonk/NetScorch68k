# Run the Mozilla JavaScript engine (js/ref) on 68k.
# cmake -DCMAKE_TOOLCHAIN_FILE=<toolchain>/m68k-apple-macos/cmake/retro68.toolchain.cmake \
#       -DTREE=<prepared tree> <this dir>
cmake_minimum_required(VERSION 3.9)
project(jstest C CXX)
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
file(GLOB JSRC ${TREE}/js/ref/js*.c ${TREE}/js/ref/pr*.c)
list(FILTER JSRC EXCLUDE REGEX "/js\\.c$|prcpucfg")
add_application(jstest CONSOLE test.c ${JSRC})
# js/ref carries its own pr*.h, so NSPR's include path must not be used here.
target_include_directories(jstest PRIVATE ${TREE}/js/ref ${ROOT}/shims)
# -m68020 alone emits 68881 code, but the libm in the toolchain is soft-float.
# Without -msoft-float, doubles returned by floor()/sqrt() are read from fp0 and are wrong.
target_compile_options(jstest PRIVATE -m68020 -msoft-float -w -std=gnu89 -DXP_MAC -DDEBUG -include time.h
	"-D__option(x)=__option_##x" -D__option_enumsalwaysint=1 -D__option_fourbyteints=1
	-D__option_bool=0 "-D__declspec(x)=" -Ddprintf=moz_dprintf)
