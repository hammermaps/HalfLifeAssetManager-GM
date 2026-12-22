#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/std.h>
#include <QColor>
#include <QPainter>

#include "formats/spr/SpriteConversion.hpp"

namespace spr
{
namespace
{
constexpr const char* MetadataFileName = "sprite.meta";
constexpr const char* MetadataHeader = "HLAM_SPRITE_EXPORT 1";

QImage PrepareCanvas(const QImage& source, const SpriteImportOptions& options,
	bool fitToCommonCanvas, int canvasWidth, int canvasHeight, int& outOriginX, int& outOriginY)
{
	QImage image = source.convertToFormat(QImage::Format_ARGB32);

	if (image.isNull())
	{
		return {};
	}

	const int maxDimension = std::clamp(options.MaxDimension, 1, 8192);

	if (options.ResizeToMaxDimension && (image.width() > maxDimension || image.height() > maxDimension))
	{
		image = image.scaled(maxDimension, maxDimension, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}

	if (fitToCommonCanvas)
	{
		QImage canvas{canvasWidth, canvasHeight, QImage::Format_ARGB32};
		canvas.fill(Qt::transparent);
		const int padX = (canvasWidth - image.width()) / 2;
		const int padY = (canvasHeight - image.height()) / 2;
		QPainter painter{&canvas};
		painter.drawImage(padX, padY, image);
		painter.end();
		image = std::move(canvas);
	}

	if (options.CenteredOrigins)
	{
		outOriginX = -(image.width() / 2);
		outOriginY = image.height() / 2;
	}
	else
	{
		outOriginX = 0;
		outOriginY = 0;
	}

	return image;
}

std::vector<QImage> PrepareImages(
	const std::vector<QImage>& images, const SpriteImportOptions& options,
	std::vector<std::pair<int, int>>& origins, std::string* error)
{
	if (images.empty())
	{
		if (error)
		{
			*error = "No source images were selected";
		}
		return {};
	}

	int maxWidth = 0;
	int maxHeight = 0;

	for (const auto& image : images)
	{
		if (image.isNull() || image.width() <= 0 || image.height() <= 0)
		{
			if (error)
			{
				*error = "One of the selected images could not be loaded";
			}
			return {};
		}

		int width = image.width();
		int height = image.height();
		const int maxDimension = std::clamp(options.MaxDimension, 1, 8192);

		if (options.ResizeToMaxDimension && (width > maxDimension || height > maxDimension))
		{
			const double scale = std::min(static_cast<double>(maxDimension) / width, static_cast<double>(maxDimension) / height);
			width = std::max(1, static_cast<int>(std::lround(width * scale)));
			height = std::max(1, static_cast<int>(std::lround(height * scale)));
		}

		maxWidth = std::max(maxWidth, width);
		maxHeight = std::max(maxHeight, height);
	}

	const int canvasWidth = options.FitToCommonCanvas ? maxWidth : 0;
	const int canvasHeight = options.FitToCommonCanvas ? maxHeight : 0;

	std::vector<QImage> prepared;
	prepared.reserve(images.size());
	origins.reserve(images.size());

	for (const auto& image : images)
	{
		int originX = 0;
		int originY = 0;
		QImage canvas = PrepareCanvas(image, options, options.FitToCommonCanvas,
			canvasWidth, canvasHeight, originX, originY);

		if (canvas.isNull())
		{
			if (error)
			{
				*error = "One of the selected images could not be converted to RGBA";
			}
			return {};
		}

		prepared.push_back(std::move(canvas));
		origins.emplace_back(originX, originY);
	}

	return prepared;
}

QImage ReplaceTransparentWithBlack(const QImage& image, int alphaThreshold)
{
	QImage result = image.convertToFormat(QImage::Format_ARGB32);

	for (int y = 0; y < result.height(); ++y)
	{
		QRgb* line = reinterpret_cast<QRgb*>(result.scanLine(y));

		for (int x = 0; x < result.width(); ++x)
		{
			if (qAlpha(line[x]) < alphaThreshold)
			{
				line[x] = qRgba(0, 0, 0, 255);
			}
		}
	}

	return result;
}

std::uint8_t FindNearestColor(const graphics::RGBPalette& palette, int firstIndex, int lastIndex,
	int r, int g, int b)
{
	int bestIndex = firstIndex;
	int bestDistance = std::numeric_limits<int>::max();

	for (int i = firstIndex; i <= lastIndex; ++i)
	{
		const auto& color = palette[i];
		const int dr = r - color.R;
		const int dg = g - color.G;
		const int db = b - color.B;
		const int distance = dr * dr + dg * dg + db * db;

		if (distance < bestDistance)
		{
			bestDistance = distance;
			bestIndex = i;

			if (distance == 0)
			{
				break;
			}
		}
	}

	return static_cast<std::uint8_t>(bestIndex);
}

graphics::RGB24 ComputeAverageTint(const std::vector<QImage>& images)
{
	double sumR = 0;
	double sumG = 0;
	double sumB = 0;
	double weight = 0;

	for (const auto& image : images)
	{
		const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);

		for (int y = 0; y < rgba.height(); ++y)
		{
			const uchar* line = rgba.constScanLine(y);

			for (int x = 0; x < rgba.width(); ++x)
			{
				const int alpha = line[x * 4 + 3];

				if (alpha <= 0)
				{
					continue;
				}

				sumR += line[x * 4 + 0] * static_cast<double>(alpha);
				sumG += line[x * 4 + 1] * static_cast<double>(alpha);
				sumB += line[x * 4 + 2] * static_cast<double>(alpha);
				weight += alpha;
			}
		}
	}

	if (weight <= 0.0)
	{
		return graphics::RGB24{255, 255, 255};
	}

	return graphics::RGB24{
		static_cast<std::uint8_t>(std::clamp(std::lround(sumR / weight), 0L, 255L)),
		static_cast<std::uint8_t>(std::clamp(std::lround(sumG / weight), 0L, 255L)),
		static_cast<std::uint8_t>(std::clamp(std::lround(sumB / weight), 0L, 255L))};
}

bool SavePng(const QImage& image, const std::filesystem::path& fileName)
{
	return !image.isNull() && image.save(QString::fromStdString(fileName.string()), "PNG");
}
}

SpriteNewDocumentResult ConvertImagesToNewSprite(
	const std::vector<QImage>& images, const SpriteImportOptions& options,
	const indexedimage::ProgressCallback& progress)
{
	SpriteNewDocumentResult result;

	if (options.OneGroup && images.size() > 0 && (!std::isfinite(options.GroupInterval) || options.GroupInterval <= 0.0f))
	{
		result.Error = "Frame group interval must be a positive finite value";
		return result;
	}

	std::vector<std::pair<int, int>> origins;
	std::string prepareError;
	std::vector<QImage> prepared = PrepareImages(images, options, origins, &prepareError);

	if (!prepareError.empty() || prepared.empty())
	{
		result.Error = prepareError.empty() ? "No images could be converted" : prepareError;
		return result;
	}

	SpriteDocument document;
	document.Type = options.Type;
	document.Format = options.Format;
	document.Sync = options.Sync;
	document.Palette.ColorCount = MaxPaletteColors;
	document.Palette.Colors = {};

	std::vector<SpriteFrame> frames;
	frames.reserve(prepared.size());

	if (options.Format == TextureFormat::IndexAlpha)
	{
		const graphics::RGB24 tint = ComputeAverageTint(prepared);
		for (int i = 0; i < MaxPaletteColors; ++i)
		{
			document.Palette.Colors[i] = tint;
		}

		for (std::size_t index = 0; index < prepared.size(); ++index)
		{
			const QImage rgba = prepared[index].convertToFormat(QImage::Format_RGBA8888);
			SpriteFrame frame;
			frame.OriginX = origins[index].first;
			frame.OriginY = origins[index].second;
			frame.Width = rgba.width();
			frame.Height = rgba.height();
			frame.Pixels.resize(static_cast<std::size_t>(frame.Width) * frame.Height);

			for (int y = 0; y < rgba.height(); ++y)
			{
				const uchar* line = rgba.constScanLine(y);
				for (int x = 0; x < rgba.width(); ++x)
				{
					frame.Pixels[static_cast<std::size_t>(y) * frame.Width + x] = line[x * 4 + 3];
				}
			}

			frames.push_back(std::move(frame));
			if (progress && !progress(index + 1, prepared.size() * 2))
			{
				result.Error = "Cancelled";
				return result;
			}
		}
	}
	else
	{
		std::vector<QImage> conversionImages;
		conversionImages.reserve(prepared.size());

		if (options.Format == TextureFormat::Normal || options.Format == TextureFormat::Additive)
		{
			for (const auto& image : prepared)
			{
				conversionImages.push_back(ReplaceTransparentWithBlack(image, std::clamp(options.AlphaThreshold, 0, 255)));
			}
		}
		else
		{
			conversionImages = prepared;
		}

		indexedimage::Options conversionOptions;
		conversionOptions.Quantization = options.Quantization;
		conversionOptions.Dither = options.Dither;
		conversionOptions.Masked = options.Format == TextureFormat::AlphaTest;
		conversionOptions.AlphaThreshold = options.AlphaThreshold;

		const indexedimage::MultiResult conversion = indexedimage::ConvertImages(conversionImages, conversionOptions, progress);
		if (conversion.Cancelled)
		{
			result.Error = "Cancelled";
			return result;
		}
		document.Palette.Colors = conversion.Palette;
		document.Palette.ColorCount = MaxPaletteColors;

		for (std::size_t index = 0; index < prepared.size(); ++index)
		{
			SpriteFrame frame;
			frame.OriginX = origins[index].first;
			frame.OriginY = origins[index].second;
			frame.Width = prepared[index].width();
			frame.Height = prepared[index].height();
			frame.Pixels = conversion.Images[index];
			frames.push_back(std::move(frame));
		}
	}

	if (frames.empty())
	{
		result.Error = "No frames were produced";
		return result;
	}

	if (options.OneGroup)
	{
		SpriteFrameEntry entry;
		entry.Type = FrameType::Group;
		entry.Frames = std::move(frames);
		entry.Intervals.resize(entry.Frames.size());
		float accumulated = 0.0f;

		for (std::size_t i = 0; i < entry.Intervals.size(); ++i)
		{
			accumulated += options.GroupInterval;
			entry.Intervals[i] = accumulated;
		}

		document.Entries.push_back(std::move(entry));
	}
	else
	{
		for (auto& frame : frames)
		{
			SpriteFrameEntry entry;
			entry.Type = FrameType::Single;
			entry.SingleFrame = std::move(frame);
			document.Entries.push_back(std::move(entry));
		}
	}

	document.RecalculateBoundsAndRadius();

	std::string validationError;
	if (!document.Validate(&validationError))
	{
		result.Error = validationError;
		return result;
	}

	result.Document = std::move(document);
	return result;
}

std::vector<SpriteFrame> ConvertImagesUsingDocumentPalette(
	const std::vector<QImage>& images, const SpriteDocument& document,
	const SpriteImportOptions& options, std::string* error,
	const indexedimage::ProgressCallback& progress)
{
	std::vector<SpriteFrame> frames;
	std::vector<std::pair<int, int>> origins;
	std::string prepareError;
	std::vector<QImage> prepared = PrepareImages(images, options, origins, &prepareError);

	if (!prepareError.empty() || prepared.empty())
	{
		if (error)
		{
			*error = prepareError.empty() ? "No images could be converted" : prepareError;
		}
		return {};
	}

	const int paletteCount = std::clamp(document.Palette.ColorCount, 1, MaxPaletteColors);

	for (std::size_t index = 0; index < prepared.size(); ++index)
	{
		const QImage rgba = prepared[index].convertToFormat(QImage::Format_RGBA8888);
		SpriteFrame frame;
		frame.OriginX = origins[index].first;
		frame.OriginY = origins[index].second;
		frame.Width = rgba.width();
		frame.Height = rgba.height();
		frame.Pixels.resize(static_cast<std::size_t>(frame.Width) * frame.Height);

		if (document.Format == TextureFormat::IndexAlpha)
		{
			for (int y = 0; y < rgba.height(); ++y)
			{
				const uchar* line = rgba.constScanLine(y);
				for (int x = 0; x < rgba.width(); ++x)
				{
					frame.Pixels[static_cast<std::size_t>(y) * frame.Width + x] = line[x * 4 + 3];
				}
			}
		}
		else if (document.Format == TextureFormat::AlphaTest)
		{
			const int alphaThreshold = std::clamp(options.AlphaThreshold, 0, 255);
			const int lastOpaque = paletteCount == MaxPaletteColors ? MaxPaletteColors - 2 : paletteCount - 1;

			for (int y = 0; y < rgba.height(); ++y)
			{
				const uchar* line = rgba.constScanLine(y);
				for (int x = 0; x < rgba.width(); ++x)
				{
					const std::size_t offset = static_cast<std::size_t>(y) * frame.Width + x;

					if (line[x * 4 + 3] < alphaThreshold)
					{
						frame.Pixels[offset] = static_cast<std::uint8_t>(graphics::RGBPalette::AlphaIndex);
					}
					else
					{
						frame.Pixels[offset] = FindNearestColor(document.Palette.Colors, 0, std::max(0, lastOpaque),
							line[x * 4 + 0], line[x * 4 + 1], line[x * 4 + 2]);
					}
				}
			}
		}
		else
		{
			const QImage work = ReplaceTransparentWithBlack(prepared[index], std::clamp(options.AlphaThreshold, 0, 255));
			const QImage workRgba = work.convertToFormat(QImage::Format_RGBA8888);

			for (int y = 0; y < workRgba.height(); ++y)
			{
				const uchar* line = workRgba.constScanLine(y);
				for (int x = 0; x < workRgba.width(); ++x)
				{
					frame.Pixels[static_cast<std::size_t>(y) * frame.Width + x] = FindNearestColor(
						document.Palette.Colors, 0, paletteCount - 1,
						line[x * 4 + 0], line[x * 4 + 1], line[x * 4 + 2]);
				}
			}
		}

		frames.push_back(std::move(frame));

		if (progress && !progress(index + 1, prepared.size()))
		{
			if (error)
			{
				*error = "Cancelled";
			}
			return {};
		}
	}

	return frames;
}

QImage DecodeSpriteFrameToQImage(const SpriteDocument& document, const SpriteFrame& frame)
{
	if (frame.Width <= 0 || frame.Height <= 0 || !frame.HasValidPixelLayout())
	{
		return {};
	}

	QImage image{frame.Width, frame.Height, QImage::Format_ARGB32};
	const int paletteCount = std::clamp(document.Palette.ColorCount, 1, MaxPaletteColors);
	const auto tint = document.Palette.Colors[MaxPaletteColors - 1];

	for (int y = 0; y < frame.Height; ++y)
	{
		QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));

		for (int x = 0; x < frame.Width; ++x)
		{
			const std::uint8_t pixel = frame.Pixels[static_cast<std::size_t>(y) * frame.Width + x];

			switch (document.Format)
			{
			case TextureFormat::Normal:
			case TextureFormat::Additive:
			{
				const auto& color = document.Palette.Colors[std::min<int>(pixel, paletteCount - 1)];
				line[x] = qRgba(color.R, color.G, color.B, 255);
				break;
			}
			case TextureFormat::IndexAlpha:
			{
				line[x] = qRgba(tint.R, tint.G, tint.B, pixel);
				break;
			}
			case TextureFormat::AlphaTest:
			{
				if (pixel == graphics::RGBPalette::AlphaIndex)
				{
					line[x] = qRgba(0, 0, 0, 0);
				}
				else
				{
					const auto& color = document.Palette.Colors[std::min<int>(pixel, paletteCount - 1)];
					line[x] = qRgba(color.R, color.G, color.B, 255);
				}
				break;
			}
			}
		}
	}

	return image;
}

bool ExportSpriteFramesToDirectory(
	const SpriteDocument& document, const std::filesystem::path& directory, std::string* error)
{
	std::error_code fsError;
	std::filesystem::create_directories(directory, fsError);
	if (fsError)
	{
		if (error)
		{
			*error = fmt::format("Unable to create export directory {}: {}", directory, fsError.message());
		}
		return false;
	}

	int flattenedIndex = 0;
	std::ostringstream metadata;
	metadata << MetadataHeader << "\n";
	metadata << "type " << static_cast<int>(document.Type) << "\n";
	metadata << "format " << static_cast<int>(document.Format) << "\n";
	metadata << "sync " << static_cast<int>(document.Sync) << "\n";
	metadata << "beamlength " << document.BeamLength << "\n";
	metadata << "maxwidth " << document.MaxWidth << "\n";
	metadata << "maxheight " << document.MaxHeight << "\n";
	metadata << "radius " << document.BoundingRadius << "\n";
	metadata << "entries " << document.Entries.size() << "\n";

	for (const auto& entry : document.Entries)
	{
		const std::size_t frameCount = entry.GetFrameCount();
		metadata << "entry " << static_cast<int>(entry.Type) << " " << frameCount << "\n";

		for (std::size_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
		{
			const SpriteFrame* frame = entry.GetFrame(frameIndex);
			if (!frame)
			{
				continue;
			}

			const std::string fileName = fmt::format("frame_{:04}.png", flattenedIndex++);
			const QImage image = DecodeSpriteFrameToQImage(document, *frame);

			if (!SavePng(image, directory / fileName))
			{
				if (error)
				{
					*error = fmt::format("Unable to write frame image {}", (directory / fileName).string());
				}
				return false;
			}

			const float interval = entry.IsGroup() && frameIndex < entry.Intervals.size()
				? entry.Intervals[frameIndex]
				: 0.0f;
			metadata << "frame " << fileName << " " << frame->OriginX << " " << frame->OriginY << " "
				<< interval << "\n";
		}
	}

	std::ofstream metaOut{directory / MetadataFileName};
	if (!metaOut)
	{
		if (error)
		{
			*error = fmt::format("Unable to write metadata file {}", (directory / MetadataFileName).string());
		}
		return false;
	}

	metaOut << metadata.str();
	return static_cast<bool>(metaOut);
}

SpriteImportMetadata LoadSpriteExportMetadata(const std::filesystem::path& directory)
{
	SpriteImportMetadata metadata;
	const std::filesystem::path metaPath = directory / MetadataFileName;

	std::ifstream metaIn{metaPath};
	if (!metaIn)
	{
		return metadata;
	}

	std::string line;
	if (!std::getline(metaIn, line))
	{
		return metadata;
	}

	std::istringstream headerStream{line};
	std::string marker;
	int version = 0;
	headerStream >> marker >> version;
	if (marker != "HLAM_SPRITE_EXPORT" || version != 1)
	{
		return metadata;
	}

	int declaredEntries = 0;
	int parsedEntries = 0;
	SpriteImportMetadataEntry* currentEntry = nullptr;

	while (std::getline(metaIn, line))
	{
		if (line.empty() || line[0] == '#')
		{
			continue;
		}

		std::istringstream stream{line};
		std::string key;
		stream >> key;

		if (key == "type")
		{
			int value = 0;
			stream >> value;
			OrientationFromInt(value, metadata.Type);
		}
		else if (key == "format")
		{
			int value = 0;
			stream >> value;
			TextureFormatFromInt(value, metadata.Format);
		}
		else if (key == "sync")
		{
			int value = 0;
			stream >> value;
			SyncTypeFromInt(value, metadata.Sync);
		}
		else if (key == "beamlength")
		{
			stream >> metadata.BeamLength;
		}
		else if (key == "maxwidth")
		{
			stream >> metadata.MaxWidth;
		}
		else if (key == "maxheight")
		{
			stream >> metadata.MaxHeight;
		}
		else if (key == "radius")
		{
			stream >> metadata.BoundingRadius;
		}
		else if (key == "entries")
		{
			stream >> declaredEntries;
		}
		else if (key == "entry")
		{
			int typeValue = 0;
			std::size_t frameCount = 0;
			stream >> typeValue >> frameCount;

			SpriteImportMetadataEntry entry;
			FrameType type;
			if (!FrameTypeFromInt(typeValue, type))
			{
				return {};
			}
			entry.Type = type;
			metadata.Entries.push_back(std::move(entry));
			currentEntry = &metadata.Entries.back();
			++parsedEntries;
			(void)frameCount;
		}
		else if (key == "frame" && currentEntry)
		{
			SpriteImportMetadataFrame frame;
			stream >> frame.FileName >> frame.OriginX >> frame.OriginY >> frame.Interval;
			if (!stream)
			{
				return {};
			}
			currentEntry->Frames.push_back(std::move(frame));
		}
	}

	if (metadata.Entries.empty() || (declaredEntries > 0 && parsedEntries != declaredEntries))
	{
		return {};
	}

	for (const auto& entry : metadata.Entries)
	{
		if (entry.Frames.empty())
		{
			return {};
		}

		for (const auto& frame : entry.Frames)
		{
			if (!std::filesystem::exists(directory / frame.FileName))
			{
				return {};
			}
		}
	}

	metadata.Present = true;
	return metadata;
}

bool ApplySpriteImportMetadata(SpriteDocument& document, const SpriteImportMetadata& metadata, std::string* error)
{
	if (!metadata.Present)
	{
		return true;
	}

	std::size_t totalFrames = 0;
	for (const auto& entry : metadata.Entries)
	{
		totalFrames += entry.Frames.size();
	}

	const std::size_t frameCount = document.GetTotalFrameCount();
	if (totalFrames != frameCount)
	{
		if (error)
		{
			*error = fmt::format("Sprite metadata describes {} frames, but {} frames were imported", totalFrames, frameCount);
		}
		return false;
	}

	std::vector<SpriteFrame> flattened;
	flattened.reserve(frameCount);
	for (const auto& entry : document.Entries)
	{
		for (auto* frame : const_cast<SpriteFrameEntry&>(entry).GetAllFrames())
		{
			flattened.push_back(std::move(*frame));
		}
	}

	std::vector<SpriteFrameEntry> newEntries;
	newEntries.reserve(metadata.Entries.size());
	std::size_t cursor = 0;

	for (const auto& metaEntry : metadata.Entries)
	{
		SpriteFrameEntry entry;
		entry.Type = metaEntry.Type;

		if (metaEntry.Type == FrameType::Single)
		{
			entry.SingleFrame = std::move(flattened[cursor]);
			entry.SingleFrame.OriginX = metaEntry.Frames[0].OriginX;
			entry.SingleFrame.OriginY = metaEntry.Frames[0].OriginY;
			++cursor;
		}
		else
		{
			entry.Frames.reserve(metaEntry.Frames.size());
			entry.Intervals.reserve(metaEntry.Frames.size());

			for (const auto& metaFrame : metaEntry.Frames)
			{
				SpriteFrame frame = std::move(flattened[cursor++]);
				frame.OriginX = metaFrame.OriginX;
				frame.OriginY = metaFrame.OriginY;
				entry.Frames.push_back(std::move(frame));
				entry.Intervals.push_back(metaFrame.Interval);
			}

			// Rebuild sane intervals if metadata omitted or corrupted them.
			bool intervalsValid = entry.Intervals.size() == entry.Frames.size();
			float previous = 0.0f;
			for (std::size_t i = 0; intervalsValid && i < entry.Intervals.size(); ++i)
			{
				if (!std::isfinite(entry.Intervals[i]) || entry.Intervals[i] <= 0.0f || entry.Intervals[i] < previous)
				{
					intervalsValid = false;
				}
				previous = entry.Intervals[i];
			}

			if (!intervalsValid)
			{
				std::vector<float> durations(entry.Frames.size(), 0.1f);
				entry.RebuildCumulativeIntervals(durations);
			}
		}

		newEntries.push_back(std::move(entry));
	}

	document.Entries = std::move(newEntries);
	document.Type = metadata.Type;
	document.Format = metadata.Format;
	document.Sync = metadata.Sync;
	document.BeamLength = metadata.BeamLength;

	document.RecalculateMaxDimensions();
	if (metadata.MaxWidth > document.MaxWidth && metadata.MaxHeight > document.MaxHeight)
	{
		document.MaxWidth = metadata.MaxWidth;
		document.MaxHeight = metadata.MaxHeight;
	}

	if (std::isfinite(metadata.BoundingRadius) && metadata.BoundingRadius >= 0.0f)
	{
		document.BoundingRadius = metadata.BoundingRadius;
	}
	else
	{
		document.RecalculateBoundsAndRadius();
	}

	return document.Validate(error);
}
}
