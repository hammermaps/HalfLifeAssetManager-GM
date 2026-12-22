#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

#include <fmt/format.h>

#include "formats/wad/WadArchive.hpp"

namespace wad
{
static char ToLowerAscii(char value)
{
	if (value >= 'A' && value <= 'Z')
	{
		return static_cast<char>(value - 'A' + 'a');
	}

	return value;
}

bool WadLumpNamesEqual(std::string_view lhs, std::string_view rhs)
{
	if (lhs.size() != rhs.size())
	{
		return false;
	}

	for (std::size_t i = 0; i < lhs.size(); ++i)
	{
		if (ToLowerAscii(lhs[i]) != ToLowerAscii(rhs[i]))
		{
			return false;
		}
	}

	return true;
}

bool IsWadLumpNameValid(const std::string& name, std::string* reason)
{
	auto fail = [reason](std::string message)
	{
		if (reason)
		{
			*reason = std::move(message);
		}

		return false;
	};

	if (name.empty())
	{
		return fail("Texture name cannot be empty");
	}

	if (name.size() > MaxTextureNameLength)
	{
		return fail(fmt::format("Texture name is {} bytes long; WAD3 names are limited to {} characters",
			name.size(), MaxTextureNameLength));
	}

	for (const unsigned char ch : name)
	{
		if (ch < 33 || ch > 126)
		{
			return fail("Texture name contains whitespace or non-printable characters");
		}

		switch (ch)
		{
		case '/':
		case '\\':
		case ':':
		case '*':
		case '?':
		case '"':
		case '<':
		case '>':
		case '|':
			return fail(fmt::format("Texture name contains an invalid character '{}'", static_cast<char>(ch)));
		}
	}

	return true;
}

static std::string SanitizeName(std::string_view baseName)
{
	std::string result;
	result.reserve(baseName.size());

	for (const unsigned char ch : baseName)
	{
		if (ch >= 33 && ch <= 126)
		{
			switch (ch)
			{
			case '/':
			case '\\':
			case ':':
			case '*':
			case '?':
			case '"':
			case '<':
			case '>':
			case '|':
				result.push_back('_');
				break;

			default:
				result.push_back(static_cast<char>(ch));
				break;
			}
		}
		else
		{
			result.push_back('_');
		}
	}

	while (!result.empty() && result.front() == '_')
	{
		result.erase(result.begin());
	}

	while (!result.empty() && result.back() == '_')
	{
		result.pop_back();
	}

	if (result.empty())
	{
		result = "texture";
	}

	return result;
}

std::string MakeUniqueWadTextureName(const WadArchive& archive, std::string_view baseName)
{
	const bool masked = !baseName.empty() && baseName.front() == '{';

	std::string base = SanitizeName(baseName);

	if (masked)
	{
		if (base.empty() || base.front() != '{')
		{
			base.insert(base.begin(), '{');
		}
	}
	else if (!base.empty() && base.front() == '{')
	{
		base.erase(base.begin());
		if (base.empty())
		{
			base = "texture";
		}
	}

	auto isUsed = [&](const std::string& candidate)
	{
		return std::find_if(archive.Lumps.begin(), archive.Lumps.end(), [&](const WadLump& lump)
			{
				return WadLumpNamesEqual(lump.Name, candidate);
			}) != archive.Lumps.end();
	};

	if (base.size() > MaxTextureNameLength)
	{
		base.resize(MaxTextureNameLength);
	}

	if (!isUsed(base))
	{
		return base;
	}

	const std::size_t prefixLength = masked ? 1 : 0;
	const std::string prefix = masked ? std::string{"{"} : std::string{};
	const std::string stem = base.substr(prefixLength);

	for (int index = 1; index < 100000; ++index)
	{
		const std::string suffix = fmt::format("_{}", index);
		const std::size_t available = MaxTextureNameLength - prefixLength - suffix.size();
		std::string candidate = prefix + stem.substr(0, std::min(stem.size(), available)) + suffix;

		if (!isUsed(candidate))
		{
			return candidate;
		}
	}

	// Fallback that should be unreachable in practice.
	return prefix + "tex";
}

std::vector<std::size_t> FindDuplicateLumpIndices(const WadArchive& archive)
{
	std::vector<std::size_t> duplicates;

	for (std::size_t i = 0; i < archive.Lumps.size(); ++i)
	{
		bool duplicate = false;

		for (std::size_t j = 0; j < archive.Lumps.size(); ++j)
		{
			if (i != j && WadLumpNamesEqual(archive.Lumps[i].Name, archive.Lumps[j].Name))
			{
				duplicate = true;
				break;
			}
		}

		if (duplicate)
		{
			duplicates.push_back(i);
		}
	}

	return duplicates;
}

std::vector<std::string> CollectWadSaveWarnings(const WadArchive& archive)
{
	std::vector<std::string> warnings;

	{
		std::unordered_set<std::string> seen;

		for (const auto& lump : archive.Lumps)
		{
			std::string normalized = lump.Name;
			std::transform(normalized.begin(), normalized.end(), normalized.begin(), ToLowerAscii);

			if (!normalized.empty() && !seen.insert(normalized).second)
			{
				warnings.push_back(fmt::format("Duplicate lump name: \"{}\"", lump.Name));
			}
		}
	}

	for (const auto& lump : archive.Lumps)
	{
		if (!lump.Texture || !lump.Error.empty())
		{
			continue;
		}

		const auto& texture = *lump.Texture;

		if (texture.Width < MinimumTextureDimension || texture.Height < MinimumTextureDimension
			|| texture.Width > MaximumTextureDimension || texture.Height > MaximumTextureDimension
			|| (texture.Width % TextureDimensionAlignment) != 0
			|| (texture.Height % TextureDimensionAlignment) != 0)
		{
			warnings.push_back(fmt::format(
				"Texture \"{}\" has unusual dimensions {}x{}; GoldSrc expects multiples of {} between {} and {}",
				lump.Name, texture.Width, texture.Height, TextureDimensionAlignment,
				MinimumTextureDimension, MaximumTextureDimension));
		}
	}

	return warnings;
}

bool WadTexture::HasValidMipLayout() const
{
	if (Width <= 0 || Height <= 0)
	{
		return false;
	}

	for (int level = 0; level < MipLevelCount; ++level)
	{
		const auto [width, height] = GetMipDimensions(level);

		if (width <= 0 || height <= 0)
		{
			return false;
		}

		if (Mipmaps[level].size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
		{
			return false;
		}
	}

	return true;
}

static std::uint8_t FindNearestPaletteIndex(const graphics::RGBPalette& palette, float r, float g, float b, bool masked)
{
	int bestIndex = masked ? 0 : 0;
	double bestDistance = std::numeric_limits<double>::max();

	const int last = masked ? 254 : 255;

	for (int i = 0; i <= last; ++i)
	{
		const auto& color = palette[i];
		const double dr = static_cast<double>(r) - color.R;
		const double dg = static_cast<double>(g) - color.G;
		const double db = static_cast<double>(b) - color.B;
		const double distance = dr * dr + dg * dg + db * db;

		if (distance < bestDistance)
		{
			bestDistance = distance;
			bestIndex = i;

			if (distance == 0.0)
			{
				break;
			}
		}
	}

	return static_cast<std::uint8_t>(bestIndex);
}

bool WadTexture::RegenerateMipmaps()
{
	if (Width < 8 || Height < 8 || Mipmaps[0].size() != static_cast<std::size_t>(Width) * static_cast<std::size_t>(Height))
	{
		return false;
	}

	const bool masked = IsMasked();

	for (int level = 1; level < MipLevelCount; ++level)
	{
		const auto [levelWidth, levelHeight] = GetMipDimensions(level);

		if (levelWidth <= 0 || levelHeight <= 0)
		{
			return false;
		}

		auto& destination = Mipmaps[level];
		destination.resize(static_cast<std::size_t>(levelWidth) * static_cast<std::size_t>(levelHeight));

		const int step = 1 << level;

		for (int y = 0; y < levelHeight; ++y)
		{
			for (int x = 0; x < levelWidth; ++x)
			{
				double r = 0;
				double g = 0;
				double b = 0;
				int solidCount = 0;
				int totalCount = 0;

				for (int sy = 0; sy < step; ++sy)
				{
					const int sourceY = y * step + sy;

					if (sourceY >= Height)
					{
						continue;
					}

					for (int sx = 0; sx < step; ++sx)
					{
						const int sourceX = x * step + sx;

						if (sourceX >= Width)
						{
							continue;
						}

						const auto pixel = Mipmaps[0][static_cast<std::size_t>(sourceY) * Width + sourceX];

						++totalCount;

						if (masked && pixel == graphics::RGBPalette::AlphaIndex)
						{
							continue;
						}

						const auto& color = Palette[pixel];
						r += color.R;
						g += color.G;
						b += color.B;
						++solidCount;
					}
				}

				std::uint8_t resultIndex;

				if (masked && (solidCount == 0 || solidCount * 2 < totalCount))
				{
					resultIndex = static_cast<std::uint8_t>(graphics::RGBPalette::AlphaIndex);
				}
				else
				{
					const double divisor = solidCount > 0 ? solidCount : 1;
					resultIndex = FindNearestPaletteIndex(
						Palette,
						static_cast<float>(r / divisor),
						static_cast<float>(g / divisor),
						static_cast<float>(b / divisor),
						masked);
				}

				destination[static_cast<std::size_t>(y) * levelWidth + x] = resultIndex;
			}
		}
	}

	return true;
}
}
