#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include "formats/IndexedImageConversion.hpp"
#include "formats/wad/WadTextureConversion.hpp"

namespace wad
{
namespace
{
std::string SanitizeForName(std::string_view value)
{
	std::string result;
	result.reserve(value.size());

	for (const unsigned char ch : value)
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

	return result;
}
}

std::string MakeWadTextureNameFromSource(std::string_view sourceBaseName, bool masked)
{
	std::string name = SanitizeForName(sourceBaseName);

	if (!name.empty() && name.front() == '{')
	{
		name.erase(name.begin());
	}

	if (name.empty())
	{
		name = "texture";
	}

	if (masked)
	{
		name.insert(name.begin(), '{');
	}

	if (name.size() > MaxTextureNameLength)
	{
		name.resize(MaxTextureNameLength);
	}

	return name;
}

WadTextureImportResult ConvertImageToWadTexture(
	const QImage& image, const std::string& requestedName, const WadTextureImportOptions& options)
{
	WadTextureImportResult result;
	result.SourceWidth = image.width();
	result.SourceHeight = image.height();

	if (image.isNull() || image.width() <= 0 || image.height() <= 0)
	{
		result.Error = "The source image could not be loaded";
		return result;
	}

	bool masked = options.Masked || (!requestedName.empty() && requestedName.front() == '{');

	std::string effectiveName = requestedName;

	if (masked && (effectiveName.empty() || effectiveName.front() != '{'))
	{
		effectiveName.insert(effectiveName.begin(), '{');
	}
	else if (!masked && !effectiveName.empty() && effectiveName.front() == '{')
	{
		masked = true;
	}

	if (masked && effectiveName.size() <= 1)
	{
		result.Error = "Transparent textures need a name after the '{' prefix";
		return result;
	}

	std::string nameError;

	if (!IsWadLumpNameValid(effectiveName, &nameError))
	{
		result.Error = "Invalid texture name: " + nameError;
		return result;
	}

	int maxDimension = std::clamp(options.MaxDimension, MinimumTextureDimension, MaximumTextureDimension);
	maxDimension -= maxDimension % TextureDimensionAlignment;

	if (maxDimension < MinimumTextureDimension)
	{
		maxDimension = MinimumTextureDimension;
	}

	int targetWidth = image.width();
	int targetHeight = image.height();
	bool resized = false;

	if (options.ResizeToValidDimensions)
	{
		const bool needsResize = targetWidth < MinimumTextureDimension || targetHeight < MinimumTextureDimension
			|| targetWidth > maxDimension || targetHeight > maxDimension
			|| (targetWidth % TextureDimensionAlignment) != 0
			|| (targetHeight % TextureDimensionAlignment) != 0;

		if (needsResize)
		{
			double scale = 1.0;

			if (targetWidth > maxDimension || targetHeight > maxDimension)
			{
				scale = std::min(
					static_cast<double>(maxDimension) / targetWidth,
					static_cast<double>(maxDimension) / targetHeight);
			}
			else if (targetWidth < MinimumTextureDimension || targetHeight < MinimumTextureDimension)
			{
				scale = std::max(
					static_cast<double>(MinimumTextureDimension) / targetWidth,
					static_cast<double>(MinimumTextureDimension) / targetHeight);
			}

			auto roundUpToAlignment = [](int value)
			{
				return std::max(MinimumTextureDimension,
					((value + TextureDimensionAlignment - 1) / TextureDimensionAlignment) * TextureDimensionAlignment);
			};

			int scaledWidth = std::max(1, static_cast<int>(std::lround(targetWidth * scale)));
			int scaledHeight = std::max(1, static_cast<int>(std::lround(targetHeight * scale)));

			scaledWidth = std::clamp(roundUpToAlignment(scaledWidth), MinimumTextureDimension, maxDimension);
			scaledHeight = std::clamp(roundUpToAlignment(scaledHeight), MinimumTextureDimension, maxDimension);

			targetWidth = scaledWidth;
			targetHeight = scaledHeight;
		}
	}

	if (targetWidth < MinimumTextureDimension || targetHeight < MinimumTextureDimension
		|| targetWidth > MaximumTextureDimension || targetHeight > MaximumTextureDimension
		|| (targetWidth % TextureDimensionAlignment) != 0
		|| (targetHeight % TextureDimensionAlignment) != 0)
	{
		result.Error = "Image dimensions must be multiples of 16 between 16 and 2048 pixels; enable resizing to convert it";
		return result;
	}

	QImage workImage = image;

	if (targetWidth != workImage.width() || targetHeight != workImage.height())
	{
		workImage = workImage.scaled(targetWidth, targetHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		resized = true;
	}

	workImage = workImage.convertToFormat(QImage::Format_RGBA8888);

	if (workImage.isNull())
	{
		result.Error = "The source image could not be converted to RGBA";
		return result;
	}

	result.OutputWidth = workImage.width();
	result.OutputHeight = workImage.height();
	result.Resized = resized;

	WadTexture texture;
	texture.Name = effectiveName;
	texture.Width = workImage.width();
	texture.Height = workImage.height();
	texture.Mipmaps[0].resize(static_cast<std::size_t>(texture.Width) * static_cast<std::size_t>(texture.Height));

	indexedimage::Options conversionOptions;
	conversionOptions.Quantization = options.Quantization == QuantizationMode::Fast
		? indexedimage::QuantizationMode::Fast
		: indexedimage::QuantizationMode::Quality;
	conversionOptions.Dither = options.Dither;
	conversionOptions.Masked = masked;
	conversionOptions.AlphaThreshold = options.AlphaThreshold;

	indexedimage::Result conversion = indexedimage::ConvertImage(workImage, conversionOptions);

	if (conversion.Pixels.size() != texture.Mipmaps[0].size())
	{
		result.Error = "Failed to convert the image to an indexed palette";
		return result;
	}

	texture.Palette = conversion.Palette;
	texture.Mipmaps[0] = std::move(conversion.Pixels);

	if (!texture.RegenerateMipmaps())
	{
		result.Error = "Failed to generate mipmaps for the converted texture";
		return result;
	}

	result.Texture = std::move(texture);
	return result;
}

QImage ConvertWadTextureToQImage(const WadTexture& texture, int mipLevel)
{
	if (mipLevel < 0 || mipLevel >= MipLevelCount)
	{
		return {};
	}

	const auto [width, height] = texture.GetMipDimensions(mipLevel);

	if (width <= 0 || height <= 0)
	{
		return {};
	}

	const auto& pixels = texture.Mipmaps[mipLevel];

	if (pixels.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
	{
		return {};
	}

	QImage image{width, height, QImage::Format_ARGB32};
	const bool masked = texture.IsMasked();

	for (int y = 0; y < height; ++y)
	{
		QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));

		for (int x = 0; x < width; ++x)
		{
			const std::uint8_t index = pixels[static_cast<std::size_t>(y) * width + x];

			if (masked && index == graphics::RGBPalette::AlphaIndex)
			{
				line[x] = qRgba(0, 0, 0, 0);
			}
			else
			{
				const auto& color = texture.Palette[index];
				line[x] = qRgba(color.R, color.G, color.B, 255);
			}
		}
	}

	return image;
}
}
