#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <QImage>

#include "formats/IndexedImageConversion.hpp"
#include "formats/spr/SpriteDocument.hpp"

namespace spr
{
struct SpriteImportOptions
{
	Orientation Type = Orientation::Parallel;
	TextureFormat Format = TextureFormat::AlphaTest;
	SyncType Sync = SyncType::Random;
	indexedimage::QuantizationMode Quantization = indexedimage::QuantizationMode::Quality;
	bool Dither = false;
	int AlphaThreshold = 128;
	bool FitToCommonCanvas = false;
	bool ResizeToMaxDimension = false;
	int MaxDimension = 512;
	bool OneGroup = false;
	float GroupInterval = 0.1f;
	bool CenteredOrigins = true;
};

struct SpriteNewDocumentResult
{
	SpriteDocument Document;
	std::string Error;
};

struct SpriteImportMetadataFrame
{
	std::string FileName;
	int OriginX = 0;
	int OriginY = 0;
	float Interval = 0.0f;
};

struct SpriteImportMetadataEntry
{
	FrameType Type = FrameType::Single;
	std::vector<SpriteImportMetadataFrame> Frames;
};

struct SpriteImportMetadata
{
	bool Present = false;
	Orientation Type = Orientation::Parallel;
	TextureFormat Format = TextureFormat::AlphaTest;
	SyncType Sync = SyncType::Random;
	float BeamLength = 0.0f;
	int MaxWidth = 0;
	int MaxHeight = 0;
	float BoundingRadius = 0.0f;
	std::vector<SpriteImportMetadataEntry> Entries;
};

/**
*	@brief Builds a new Sprite document from source images (all share one palette).
*/
SpriteNewDocumentResult ConvertImagesToNewSprite(
	const std::vector<QImage>& images, const SpriteImportOptions& options,
	const indexedimage::ProgressCallback& progress = {});

/**
*	@brief Converts images into frames using an existing document's format and palette.
*
*	Used for adding or replacing frames without changing colors of existing frames.
*/
std::vector<SpriteFrame> ConvertImagesUsingDocumentPalette(
	const std::vector<QImage>& images, const SpriteDocument& document,
	const SpriteImportOptions& options, std::string* error = nullptr,
	const indexedimage::ProgressCallback& progress = {});

/**
*	@brief Decodes one indexed sprite frame into an ARGB32 image.
*
*	AlphaTest: index 255 is transparent. IndexAlpha: index is alpha, palette
*	entry 255 supplies the RGB tint. Normal/Additive are opaque.
*/
QImage DecodeSpriteFrameToQImage(const SpriteDocument& document, const SpriteFrame& frame);

/**
*	@brief Exports all frames as numbered PNG files plus sprite.meta metadata.
*/
bool ExportSpriteFramesToDirectory(
	const SpriteDocument& document, const std::filesystem::path& directory, std::string* error = nullptr);

/**
*	@brief Loads sprite.meta from a directory; if absent, returns metadata with Present=false.
*/
SpriteImportMetadata LoadSpriteExportMetadata(const std::filesystem::path& directory);

/**
*	@brief Replaces document entries with metadata frame origins/intervals/groups.
*
*	The flattened frames must have the same count/order as metadata; extra metadata
*	header values are applied when valid.
*/
bool ApplySpriteImportMetadata(SpriteDocument& document, const SpriteImportMetadata& metadata, std::string* error = nullptr);
}
