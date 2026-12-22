#pragma once

#include <cstdio>
#include <filesystem>

#include "formats/pak/PakArchive.hpp"

namespace pak
{
bool IsPakFile(FILE* file);
bool IsStandardPakFile(FILE* file);
bool IsExtendedPakFile(FILE* file);

/**
*	@brief Loads a Quake/GoldSrc PACK archive or a PrimeXT PXPK archive.
*
*	Structural errors, invalid bounds, truncated data, bad checksums and
*	unsupported versions throw AssetException with a specific message.
*/
PakArchive LoadPakArchive(const std::filesystem::path& fileName, FILE* file);

std::vector<std::byte> SerializePakArchive(const PakArchive& archive, const PakSaveOptions& options = {});

/**
*	@brief Atomically writes a PACK or PXPK archive via a temporary file.
*/
void SavePakArchive(const std::filesystem::path& fileName, const PakArchive& archive,
	const PakSaveOptions& options = {});

void CreateEmptyPakArchive(const std::filesystem::path& fileName, PakFormat format);
}
