# studiomdl (QC + SMD -> MDL) as a separate tool.
#
# Never linked into HLAM, started as a subprocess only. See PROVENANCE.md.
#
# The sources are 1998 code and rely on GCC's old `-fcommon` behaviour. They
# assumed 32 bit pointers in the writer, which is changed, see PROVENANCE.md.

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
else()
	target_compile_options(studiomdl PRIVATE -w -fcommon)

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
