# Vendored Half-Life Unified SDK Map Decompiler.
#
# This is a separate .NET program, not a library: it is GPL-2.0-only while HLAM
# is not, so nothing here is ever linked into the HLAM target. HLAM starts it as
# a child process. See PROVENANCE.md for origin, patches and license details.

find_program(DOTNET_EXECUTABLE NAMES dotnet)

if (NOT DOTNET_EXECUTABLE)
	message(FATAL_ERROR
		"HLAM_MAPDECOMPILER is enabled but no 'dotnet' executable was found. "
		"Install the .NET 10 SDK or configure with -DHLAM_MAPDECOMPILER=OFF.")
endif()

set(HLAM_MAPDECOMPILER_PROJECT
	${CMAKE_CURRENT_SOURCE_DIR}/HalfLife.UnifiedSdk.MapDecompiler.CmdLine/HalfLife.UnifiedSdk.MapDecompiler.CmdLine.csproj)

# The HLAM build type does not map onto .NET configurations; debug builds of the
# tool are only useful when debugging the C# side, so default to Release.
set(HLAM_MAPDECOMPILER_CONFIGURATION "Release" CACHE STRING "Configuration used to publish the Map Decompiler")
set_property(CACHE HLAM_MAPDECOMPILER_CONFIGURATION PROPERTY STRINGS Debug Release)

if (WIN32)
	set(_hlam_mapdecompiler_default_rid "win-x64")
	set(_hlam_mapdecompiler_outputs
		${HLAM_MAPDECOMPILER_OUTPUT_DIR}/MapDecompilerCmdLine.exe
		${HLAM_MAPDECOMPILER_OUTPUT_DIR}/MapDecompilerCmdLine.dll)
elseif (APPLE)
	set(_hlam_mapdecompiler_default_rid "osx-x64")
	set(_hlam_mapdecompiler_outputs ${HLAM_MAPDECOMPILER_OUTPUT_DIR}/MapDecompilerCmdLine.dll)
else()
	if (CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
		set(_hlam_mapdecompiler_default_rid "linux-arm64")
	else()
		set(_hlam_mapdecompiler_default_rid "linux-x64")
	endif()
	set(_hlam_mapdecompiler_outputs ${HLAM_MAPDECOMPILER_OUTPUT_DIR}/MapDecompilerCmdLine.dll)
endif()

set(HLAM_MAPDECOMPILER_RID "${_hlam_mapdecompiler_default_rid}" CACHE STRING "Runtime identifier used to publish the Map Decompiler")

# Publishing writes obj/ and bin/ into the vendored project directories; both are
# gitignored by the upstream .gitignore that ships with the vendored tree.
add_custom_target(MapDecompilerTool ALL
	COMMAND ${CMAKE_COMMAND} -E make_directory ${HLAM_MAPDECOMPILER_OUTPUT_DIR}
	COMMAND ${DOTNET_EXECUTABLE} publish ${HLAM_MAPDECOMPILER_PROJECT}
		--configuration ${HLAM_MAPDECOMPILER_CONFIGURATION}
		--runtime ${HLAM_MAPDECOMPILER_RID}
		--self-contained false
		--output ${HLAM_MAPDECOMPILER_OUTPUT_DIR}
		--nologo
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
	COMMENT "Publishing Map Decompiler (${HLAM_MAPDECOMPILER_RID}, ${HLAM_MAPDECOMPILER_CONFIGURATION})"
	BYPRODUCTS ${_hlam_mapdecompiler_outputs}
	VERBATIM)

set_property(TARGET MapDecompilerTool PROPERTY FOLDER "tools")

# The optional Avalonia frontend is vendored for completeness but is not built by
# default: HLAM is the user interface for this tool.
if (HLAM_MAPDECOMPILER_GUI)
	add_custom_target(MapDecompilerGui ALL
		COMMAND ${DOTNET_EXECUTABLE} build
			${CMAKE_CURRENT_SOURCE_DIR}/HalfLife.UnifiedSdk.MapDecompiler.GUI/HalfLife.UnifiedSdk.MapDecompiler.GUI.csproj
			--configuration ${HLAM_MAPDECOMPILER_CONFIGURATION}
			--nologo
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		COMMENT "Building the vendored Map Decompiler GUI (Avalonia)"
		VERBATIM)

	set_property(TARGET MapDecompilerGui PROPERTY FOLDER "tools")
endif()
