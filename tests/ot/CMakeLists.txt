# Open Transport TCP client on 68k, using the toolchain's own OT libraries.
# cmake -DCMAKE_TOOLCHAIN_FILE=<toolchain>/m68k-apple-macos/cmake/retro68.toolchain.cmake <this dir>
cmake_minimum_required(VERSION 3.9)
project(ottest C CXX)
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
add_application(ottest CONSOLE test.c ${ROOT}/shims/otglue.c)
target_compile_options(ottest PRIVATE -m68020 -msoft-float -Wall)
target_link_libraries(ottest OpenTptInet OpenTransport OpenTransportApp)
