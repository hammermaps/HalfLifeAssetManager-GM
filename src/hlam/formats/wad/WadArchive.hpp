#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "graphics/Palette.hpp"

namespace wad
{
inline constexpr std::size_t LumpNameLength = 16;
inline constexpr std::size_t MaxTextureNameLength = 15;

inline constexpr std::uint8_t TypeLabel = 0x01;
inline constexpr std::uint8_t TypePalette = 0x40;
inline constexpr std::uint8_t TypeDdsTexture = 0x41;
inline constexpr std::uint8_t TypeGfxPicture = 0x42;
inline constexpr std::uint8_t TypeMipTexture = 0x43;
inline constexpr std::uint8_t TypeScript = 0x44;
inline constexpr std::uint8_t TypeColorMap = 0x45;
inline constexpr std::uint8_t TypeQuakeFont = 0x46;

inline constexpr std::uint8_t AttributeReadOnly = 1u << 0;
inline constexpr std::uint8_t AttributeCompressed = 1u << 1;

inline constexpr int MipLevelCount = 4;
inline constexpr int MinimumTextureDimension = 16;
inline constexpr int MaximumTextureDimension = 2048;
inline constexpr int TextureDimensionAlignment = 16;

/**
*	@brief An indexed GoldSrc miptex texture.
*/
struct WadTexture
{
	std::string Name;
	int Width = 0;
	int Height = 0;
	std::array<std::vector<std::uint8_t>, MipLevelCount> Mipmaps;
	graphics::RGBPalette Palette;

	bool IsMasked() const
	{
		return !Name.empty() && Name[0] == '{';
	}

	std::pair<int, int> GetMipDimensions(int level) const
	{
		if (level < 0 || level >= MipLevelCount)
		{
			return {0, 0};
		}

		return {Width >> level, Height >> level};
	}

	std::size_t GetMipPixelCount(int level) const
	{
		const auto [width, height] = GetMipDimensions(level);
		return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
	}

	bool HasValidMipLayout() const;

	/**
	*	@brief Rebuilds mip levels 1-3 from mip level 0 using the current palette.
	*/
	bool RegenerateMipmaps();
};

/**
*	@brief One directory entry in a WAD3 archive.
*
*	Supported texture lumps have Texture populated. Everything else is kept as
*	an opaque byte blob so editing normal textures never drops data.
*/
struct WadLump
{
	std::string Name;
	std::uint8_t Type = TypeMipTexture;
	std::uint8_t Attribs = 0;
	std::optional<WadTexture> Texture;
	std::vector<std::byte> RawData;
	std::int32_t OriginalSize = 0;
	std::string Error;

	bool IsEditableTexture() const
	{
		return Texture.has_value() && Error.empty();
	}

	bool IsSupportedTextureType() const
	{
		return Type == TypeMipTexture;
	}
};

struct WadArchive
{
	std::vector<WadLump> Lumps;
	std::vector<std::string> Warnings;

	bool IsEmpty() const { return Lumps.empty(); }
};

bool WadLumpNamesEqual(std::string_view lhs, std::string_view rhs);

bool IsWadLumpNameValid(const std::string& name, std::string* reason = nullptr);

/**
*	@brief Produces a valid, currently unused texture name derived from baseName.
*/
std::string MakeUniqueWadTextureName(const WadArchive& archive, std::string_view baseName);

/**
*	@brief Returns the indices of all lumps whose names collide (case-insensitive).
*/
std::vector<std::size_t> FindDuplicateLumpIndices(const WadArchive& archive);

/**
*	@brief Collects non-fatal issues that the user should confirm before saving.
*/
std::vector<std::string> CollectWadSaveWarnings(const WadArchive& archive);
}
