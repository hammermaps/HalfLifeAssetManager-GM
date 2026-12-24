# HLAM itself is C++ only (project(... LANGUAGES CXX)), these tools are C.
enable_language(C)

# MDL decompiler (DecompMDL) as a separate tool.
#
# The tool is a standalone program: it is never linked into HLAM. It keeps its
# own license (Half-Life 1 SDK license, see licenses/LICENSE.HalfLifeSDK.txt),
# which is why it is built as an independent executable and shipped next to the
# application like the map decompiler.

add_executable(mdldec
	src/animation.c
	src/common.c
	src/decompile.c
	src/info.c
	src/math.c
	src/model.c
	src/sprite.c
	src/studio.c
	src/texture.c
	src/wad.c
)

target_include_directories(mdldec PRIVATE src)

# Plain C, no Qt: keep AUTOMOC/AUTOUIC/AUTORCC from processing this target.
set_target_properties(mdldec PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF LINKER_LANGUAGE C)

# The sources rely on the upstream precompiled header for the base types.
target_precompile_headers(mdldec PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h")

if (MSVC)
	target_compile_options(mdldec PRIVATE /W0)
else()
	target_compile_options(mdldec PRIVATE -w)
	target_link_libraries(mdldec PRIVATE m)
endif()

# Never share the HLAM output directory: this is a separate program.
set_target_properties(mdldec PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/mdldec"
	RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/tools/mdldec"
	RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/tools/mdldec"
)

if (WIN32)
	install(TARGETS mdldec RUNTIME DESTINATION "tools/mdldec")
	install(FILES "licenses/LICENSE.HalfLifeSDK.txt" "PROVENANCE.md" DESTINATION "tools/mdldec")
endif()
