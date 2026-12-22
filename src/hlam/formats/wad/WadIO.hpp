#pragma once

#include <cstdio>
#include <filesystem>

#include "formats/wad/WadArchive.hpp"

namespace wad
{
bool IsWadFile(FILE* file);

bool IsWad3File(FILE* file);

/**
*	@brief Loads a WAD3 archive.
*
*	Structural file/header errors throw AssetException. Individual invalid or
*	unsupported lumps are kept with an Error message and/or raw bytes whenever
*	possible so other readable textures are not discarded.
*/
WadArchive LoadWadArchive(const std::filesystem::path& fileName, FILE* file);

/**
*	@brief Atomically writes a WAD3 archive via a temporary file.
*/
void SaveWadArchive(const std::filesystem::path& fileName, const WadArchive& archive);

/**
*	@brief Creates a valid empty WAD3 file.
*/
void CreateEmptyWadArchive(const std::filesystem::path& fileName);
}
