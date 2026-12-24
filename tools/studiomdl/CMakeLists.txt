# studiomdl (QC + SMD -> MDL) as a separate tool.
#
# Never linked into HLAM, started as a subprocess only. See PROVENANCE.md.
#
# The sources are 1998 code: they assume 32 bit pointers (the writer casts
# through `int`) and rely on GCC's old `-fcommon` behaviour, so a 64 bit build
# segfaults inside WriteTextures(). Build 32 bit on 64 bit hosts, exactly like
# upstream's Makefile (`ARCH=-m32`).

set(STUDIOMDL_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/src/bmpread.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/cmdlib.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/mathlib.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/scriplib.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/studiomdl.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/trilib.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/tristrip.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/write.c"
)

# HLAM itself is C++ only (project(... LANGUAGES CXX)), these tools are C.
enable_language(C)

add_executable(studiomdl ${STUDIOMDL_SOURCES})

target_include_directories(studiomdl PRIVATE src)

# Plain C, no Qt: keep AUTOMOC/AUTOUIC/AUTORCC from processing this target.
set_target_properties(studiomdl PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF LINKER_LANGUAGE C)

target_compile_definitions(studiomdl PRIVATE STUDIOMDL)

if (MSVC)
	target_compile_options(studiomdl PRIVATE /W0)
	target_compile_definitions(studiomdl PRIVATE SYSTEM_WIN32 _CONSOLE)

	if (CMAKE_SIZEOF_VOID_P EQUAL 8)
		message(WARNING "studiomdl expects 32 bit: configure HLAM as 32 bit (win32) or the tool may crash.")
	endif()
else()
	target_compile_options(studiomdl PRIVATE -w -fcommon -m32)

	# The POSIX shims the upstream Makefile defines for non-Windows systems.
	target_compile_definitions(studiomdl PRIVATE
		SYSTEM_POSIX
		HAVE_SYS_TIME_H
		HAVE_UNISTD_H
		HAVE_SYS_STAT_H
		HAVE_FCNTL_H
		HAVE_SYS_RESOURCE_H
		_strdup=strdup
		_strlwr=strlwr
		_strupr=strupr
		stricmp=strcasecmp
		_unlink=unlink
		_open=open
		_read=read
		_close=close
	)

	target_link_options(studiomdl PRIVATE -m32)
	target_link_libraries(studiomdl PRIVATE m)
endif()

set_target_properties(studiomdl PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/studiomdl"
	RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/tools/studiomdl"
	RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/tools/studiomdl"
)

if (WIN32)
	install(TARGETS studiomdl RUNTIME DESTINATION "tools/studiomdl")
	install(FILES "licenses/LICENSE.HalfLifeSDK.txt" "PROVENANCE.md" DESTINATION "tools/studiomdl")
endif()
