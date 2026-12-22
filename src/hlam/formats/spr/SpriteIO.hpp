#pragma once

#include <cstdio>
#include <filesystem>

#include "formats/spr/SpriteDocument.hpp"

namespace spr
{
bool IsSpriteFile(FILE* file);

/**
*	@brief Loads a Half-Life Sprite v2 (IDSP) file.
*
*	All structural errors, bad palettes, frame type errors, conflicting header
*	dimensions, truncated pixel data and invalid intervals throw AssetException.
*/
SpriteDocument LoadSpriteDocument(const std::filesystem::path& fileName, FILE* file);

/**
*	@brief Atomically writes a Half-Life Sprite v2 (IDSP) file via a temporary file.
*/
void SaveSpriteDocument(const std::filesystem::path& fileName, const SpriteDocument& document);

/**
*	@brief Serializes the document into bytes; useful for tests and validation.
*/
std::vector<std::byte> SerializeSpriteDocument(const SpriteDocument& document);
}
