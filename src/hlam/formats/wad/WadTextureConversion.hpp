#pragma once

#include <string>
#include <string_view>

#include <QImage>

#include "formats/wad/WadArchive.hpp"

namespace wad
{
enum class QuantizationMode
{
	Fast = 0,
	Quality
};

struct WadTextureImportOptions
{
	bool Masked = false;
	QuantizationMode Quantization = QuantizationMode::Quality;
	bool Dither = false;
	bool ResizeToValidDimensions = false;
	int MaxDimension = 512;
	int AlphaThreshold = 128;
};

struct WadTextureImportResult
{
	std::optional<WadTexture> Texture;
	std::string Error;
	int SourceWidth = 0;
	int SourceHeight = 0;
	int OutputWidth = 0;
	int OutputHeight = 0;
	bool Resized = false;
};

/**
*	@brief Builds a valid texture name from a source file's base name.
*/
std::string MakeWadTextureNameFromSource(std::string_view sourceBaseName, bool masked);

/**
*	@brief Converts an RGBA image into an indexed GoldSrc miptex-like texture.
*
*	The resulting texture always has all four mip levels populated.
*/
WadTextureImportResult ConvertImageToWadTexture(
	const QImage& image, const std::string& requestedName, const WadTextureImportOptions& options);

/**
*	@brief Decodes an indexed WAD texture mip level into an ARGB32 image.
*
*	For '{' textures palette index 255 becomes transparent.
*/
QImage ConvertWadTextureToQImage(const WadTexture& texture, int mipLevel = 0);
}
