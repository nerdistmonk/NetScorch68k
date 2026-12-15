# Makes sure the application's resource map starts at an even offset in its
# resource fork. The Finder won't launch an app whose map is at an odd
# offset (error -192, resNotFound), and Retro68's Rez doesn't pad resource
# data, so the map lands on whatever offset the resources' lengths add up
# to; the linker's 'RELA' data changes length with the code. If the map is
# odd, the app is rebuilt by Rez from itself plus a 1-byte 'PAD ' resource,
# which adds 5 bytes (length and data) before the map, and Rez's copies
# (.dsk, .APPL, %.ad) are rewritten to match.
# Run in the build folder as:
# cmake -DREZ=<Rez> -DNAME=<app name> -P evenmap.cmake

function(map_offset bin out)
	# MacBinary: the data fork follows the 128-byte header, padded to 128;
	# the resource fork follows it, and its bytes 4-7 are the map offset.
	file(READ "${bin}" hdr OFFSET 83 LIMIT 4 HEX)
	math(EXPR datalen "0x${hdr}")
	math(EXPR rsrc "128 + (${datalen} + 127) / 128 * 128")
	file(READ "${bin}" map OFFSET ${rsrc} LIMIT 8 HEX)
	string(SUBSTRING "${map}" 8 8 map)
	math(EXPR map "0x${map}")
	set(${out} ${map} PARENT_SCOPE)
endfunction()

set(bin "${NAME}.bin")
map_offset("${bin}" map)
math(EXPR odd "${map} % 2")
if(NOT odd)
	return()
endif()

file(READ "${bin}" type OFFSET 65 LIMIT 4)
file(READ "${bin}" creator OFFSET 69 LIMIT 4)
# file(READ) adds a newline here.
string(SUBSTRING "${type}" 0 4 type)
string(SUBSTRING "${creator}" 0 4 creator)
file(WRITE "${NAME}.pad.r" "data 'PAD ' (128) { $\"00\" };\n")
file(RENAME "${bin}" "${NAME}.odd.bin")
execute_process(
	COMMAND "${REZ}" "${NAME}.pad.r" --copy "${NAME}.odd.bin" -o "${bin}"
		-t "${type}" -c "${creator}"
		--cc "${NAME}.dsk" --cc "${NAME}.APPL" --cc "%${NAME}.ad"
	RESULT_VARIABLE rc)
file(REMOVE "${NAME}.odd.bin" "${NAME}.pad.r")
if(NOT rc EQUAL 0)
	file(REMOVE "${bin}")
	message(FATAL_ERROR "Rez failed padding ${bin}")
endif()
map_offset("${bin}" map)
math(EXPR odd "${map} % 2")
if(odd)
	file(REMOVE "${bin}")
	message(FATAL_ERROR "${bin}: resource map still at odd offset ${map}")
endif()
