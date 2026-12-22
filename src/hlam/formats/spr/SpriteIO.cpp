#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/std.h>
#include <qfile.h>

#include "application/AssetIO.hpp"
#include "formats/spr/SpriteIO.hpp"
#include "utility/IOUtils.hpp"

namespace spr
{
namespace
{
constexpr std::size_t FrameTypeSize = 4;
constexpr std::size_t GroupHeaderSize = 8; // numframes + intervals count

std::uint32_t ReadU32(const std::byte* data)
{
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
	return static_cast<std::uint32_t>(bytes[0])
		| (static_cast<std::uint32_t>(bytes[1]) << 8)
		| (static_cast<std::uint32_t>(bytes[2]) << 16)
		| (static_cast<std::uint32_t>(bytes[3]) << 24);
}

std::int32_t ReadI32(const std::byte* data)
{
	return static_cast<std::int32_t>(ReadU32(data));
}

std::uint16_t ReadU16(const std::byte* data)
{
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
	return static_cast<std::uint16_t>(bytes[0] | (static_cast<std::uint16_t>(bytes[1]) << 8));
}

float ReadF32(const std::byte* data)
{
	const std::uint32_t bits = ReadU32(data);
	float value = 0.0f;
	static_assert(sizeof(float) == sizeof(bits));
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

void AppendU16(std::vector<std::byte>& out, std::uint16_t value)
{
	out.push_back(static_cast<std::byte>(value & 0xFF));
	out.push_back(static_cast<std::byte>((value >> 8) & 0xFF));
}

void AppendU32(std::vector<std::byte>& out, std::uint32_t value)
{
	for (int i = 0; i < 4; ++i)
	{
		out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFF));
	}
}

void AppendI32(std::vector<std::byte>& out, std::int32_t value)
{
	AppendU32(out, static_cast<std::uint32_t>(value));
}

void AppendF32(std::vector<std::byte>& out, float value)
{
	std::uint32_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	AppendU32(out, bits);
}

void AppendBytes(std::vector<std::byte>& out, const void* data, std::size_t size)
{
	const auto* bytes = reinterpret_cast<const std::byte*>(data);
	out.insert(out.end(), bytes, bytes + size);
}

bool HasRange(std::size_t offset, std::size_t size, std::size_t total)
{
	return offset <= total && size <= total - offset;
}

std::string FormatDimensions(int width, int height)
{
	return fmt::format("{}x{}", width, height);
}

SpriteFrame ReadFrame(
	const std::vector<std::byte>& data,
	std::size_t& offset,
	std::int32_t maxWidth,
	std::int32_t maxHeight,
	std::size_t entryIndex,
	std::size_t frameIndex)
{
	const auto& bytes = data;

	if (!HasRange(offset, FrameHeaderSize, bytes.size()))
	{
		throw AssetException{fmt::format("Sprite frame {} of entry {} has a truncated header", frameIndex, entryIndex)};
	}

	SpriteFrame frame;
	frame.OriginX = ReadI32(bytes.data() + offset);
	frame.OriginY = ReadI32(bytes.data() + offset + 4);
	frame.Width = ReadI32(bytes.data() + offset + 8);
	frame.Height = ReadI32(bytes.data() + offset + 12);
	offset += FrameHeaderSize;

	if (frame.Width <= 0 || frame.Height <= 0)
	{
		throw AssetException{fmt::format("Sprite frame {} of entry {} has invalid dimensions {}",
			frameIndex, entryIndex, FormatDimensions(frame.Width, frame.Height))};
	}

	if (frame.Width > maxWidth || frame.Height > maxHeight)
	{
		throw AssetException{fmt::format("Sprite frame {} of entry {} is {}, exceeding header maximum {}",
			frameIndex, entryIndex, FormatDimensions(frame.Width, frame.Height), FormatDimensions(maxWidth, maxHeight))};
	}

	const std::uint64_t pixelCount = static_cast<std::uint64_t>(frame.Width) * static_cast<std::uint64_t>(frame.Height);
	if (pixelCount > std::numeric_limits<std::size_t>::max())
	{
		throw AssetException{fmt::format("Sprite frame {} of entry {} is too large", frameIndex, entryIndex)};
	}

	const std::size_t pixelBytes = static_cast<std::size_t>(pixelCount);
	if (!HasRange(offset, pixelBytes, bytes.size()))
	{
		throw AssetException{fmt::format("Sprite frame {} of entry {} is truncated ({} pixels, {} bytes available)",
			frameIndex, entryIndex, pixelCount, bytes.size() - std::min(offset, bytes.size()))};
	}

	frame.Pixels.assign(
		reinterpret_cast<const std::uint8_t*>(bytes.data() + offset),
		reinterpret_cast<const std::uint8_t*>(bytes.data() + offset + pixelBytes));
	offset += pixelBytes;
	return frame;
}
}

bool IsSpriteFile(FILE* file)
{
	if (!file)
	{
		return false;
	}

	const long originalPosition = std::ftell(file);
	if (originalPosition < 0)
	{
		return false;
	}

	char ident[IdentSize];
	const std::size_t read = std::fread(ident, 1, IdentSize, file);
	std::fseek(file, originalPosition, SEEK_SET);

	return read == IdentSize && std::memcmp(ident, "IDSP", IdentSize) == 0;
}

SpriteDocument LoadSpriteDocument(const std::filesystem::path& fileName, FILE* file)
{
	if (!file)
	{
		throw AssetException{fmt::format("Unable to open sprite file {}", fileName)};
	}

	if (std::fseek(file, 0, SEEK_END) != 0)
	{
		throw AssetException{fmt::format("Unable to seek in sprite file {}", fileName)};
	}

	const long fileSizeLong = std::ftell(file);
	if (fileSizeLong < 0)
	{
		throw AssetException{fmt::format("Unable to determine size of sprite file {}", fileName)};
	}

	const std::size_t fileSize = static_cast<std::size_t>(fileSizeLong);
	if (std::fseek(file, 0, SEEK_SET) != 0)
	{
		throw AssetException{fmt::format("Unable to rewind sprite file {}", fileName)};
	}

	std::vector<std::byte> bytes(fileSize);
	if (fileSize > 0 && std::fread(bytes.data(), 1, fileSize, file) != fileSize)
	{
		throw AssetException{fmt::format("Unable to read sprite file {}", fileName)};
	}

	if (bytes.size() < IdentSize || std::memcmp(bytes.data(), "IDSP", IdentSize) != 0)
	{
		throw AssetException{fmt::format("'{}' is not a Half-Life sprite (missing IDSP signature)", fileName)};
	}

	if (bytes.size() < HeaderSize)
	{
		throw AssetException{fmt::format("Sprite header is truncated ({} bytes, expected {})", bytes.size(), HeaderSize)};
	}

	const std::int32_t version = ReadI32(bytes.data() + 4);
	if (version != VersionHalfLife)
	{
		throw AssetException{fmt::format("Unsupported sprite version {} (only Half-Life IDSP version {} is supported)", version, VersionHalfLife)};
	}

	SpriteDocument document;

	const std::int32_t typeValue = ReadI32(bytes.data() + 8);
	if (!OrientationFromInt(typeValue, document.Type))
	{
		throw AssetException{fmt::format("Sprite header has unknown orientation type {}", typeValue)};
	}

	const std::int32_t formatValue = ReadI32(bytes.data() + 12);
	if (!TextureFormatFromInt(formatValue, document.Format))
	{
		throw AssetException{fmt::format("Sprite header has unknown texture format {}", formatValue)};
	}

	document.BoundingRadius = ReadF32(bytes.data() + 16);
	if (!std::isfinite(document.BoundingRadius) || document.BoundingRadius < 0.0f)
	{
		throw AssetException{fmt::format("Sprite header has invalid bounding radius {}", document.BoundingRadius)};
	}

	document.MaxWidth = ReadI32(bytes.data() + 20);
	document.MaxHeight = ReadI32(bytes.data() + 24);
	if (document.MaxWidth <= 0 || document.MaxHeight <= 0)
	{
		throw AssetException{fmt::format("Sprite header has invalid maximum dimensions {}", FormatDimensions(document.MaxWidth, document.MaxHeight))};
	}

	const std::int32_t entryCount = ReadI32(bytes.data() + 28);
	if (entryCount <= 0)
	{
		throw AssetException{fmt::format("Sprite header contains no frame entries")};
	}

	// Each top-level entry needs at least a 4-byte frame type and a 16-byte
	// frame header (or group header with one interval); reject absurd counts
	// before allocating or looping.
	const std::size_t minimumEntrySize = FrameTypeSize + FrameHeaderSize;
	if (static_cast<std::size_t>(entryCount) > (bytes.size() - HeaderSize) / minimumEntrySize + 1)
	{
		throw AssetException{fmt::format("Sprite header declares {} entries, which cannot fit into {} bytes", entryCount, bytes.size())};
	}

	document.BeamLength = ReadF32(bytes.data() + 32);
	if (!std::isfinite(document.BeamLength))
	{
		throw AssetException{fmt::format("Sprite header has non-finite beam length")};
	}

	const std::int32_t syncValue = ReadI32(bytes.data() + 36);
	if (!SyncTypeFromInt(syncValue, document.Sync))
	{
		throw AssetException{fmt::format("Sprite header has unknown sync type {}", syncValue)};
	}

	std::size_t offset = HeaderSize;

	if (!HasRange(offset, 2, bytes.size()))
	{
		throw AssetException{fmt::format("Sprite palette header is truncated")};
	}

	const std::uint16_t paletteCount = ReadU16(bytes.data() + offset);
	offset += 2;
	if (paletteCount == 0 || paletteCount > MaxPaletteColors)
	{
		throw AssetException{fmt::format("Sprite palette has invalid color count {}", paletteCount)};
	}

	const std::size_t paletteBytes = static_cast<std::size_t>(paletteCount) * 3;
	if (!HasRange(offset, paletteBytes, bytes.size()))
	{
		throw AssetException{fmt::format("Sprite palette is truncated ({} entries, {} bytes available)",
			paletteCount, bytes.size() - std::min(offset, bytes.size()))};
	}

	document.Palette = {};
	document.Palette.ColorCount = paletteCount;
	for (std::size_t i = 0; i < paletteCount; ++i)
	{
		const auto* color = reinterpret_cast<const std::uint8_t*>(bytes.data() + offset + i * 3);
		document.Palette.Colors[i] = graphics::RGB24{color[0], color[1], color[2]};
	}
	offset += paletteBytes;

	document.Entries.reserve(static_cast<std::size_t>(entryCount));

	for (std::int32_t entryIndex = 0; entryIndex < entryCount; ++entryIndex)
	{
		if (!HasRange(offset, FrameTypeSize, bytes.size()))
		{
			throw AssetException{fmt::format("Sprite frame type for entry {} is truncated", entryIndex)};
		}

		const std::int32_t frameTypeValue = ReadI32(bytes.data() + offset);
		offset += FrameTypeSize;

		FrameType frameType;
		if (!FrameTypeFromInt(frameTypeValue, frameType))
		{
			throw AssetException{fmt::format("Sprite entry {} has unknown frame type {}", entryIndex, frameTypeValue)};
		}

		SpriteFrameEntry entry;
		entry.Type = frameType;

		if (frameType == FrameType::Single)
		{
			entry.SingleFrame = ReadFrame(bytes, offset, document.MaxWidth, document.MaxHeight,
				static_cast<std::size_t>(entryIndex), 0);
		}
		else
		{
			if (!HasRange(offset, 4, bytes.size()))
			{
				throw AssetException{fmt::format("Sprite group {} frame count is truncated", entryIndex)};
			}

			const std::int32_t groupFrameCount = ReadI32(bytes.data() + offset);
			offset += 4;

			if (groupFrameCount <= 0)
			{
				throw AssetException{fmt::format("Sprite group {} contains no frames", entryIndex)};
			}

			if (frameType == FrameType::Angled && groupFrameCount != AngledFrameCount)
			{
				throw AssetException{fmt::format("Sprite angled group {} has {} directions (expected {})",
					entryIndex, groupFrameCount, AngledFrameCount)};
			}

			if (static_cast<std::size_t>(groupFrameCount) > (bytes.size() - offset) / FrameHeaderSize)
			{
				throw AssetException{fmt::format("Sprite group {} frame count {} cannot fit into the file", entryIndex, groupFrameCount)};
			}

			const std::size_t intervalBytes = static_cast<std::size_t>(groupFrameCount) * 4;
			if (!HasRange(offset, intervalBytes, bytes.size()))
			{
				throw AssetException{fmt::format("Sprite group {} intervals are truncated", entryIndex)};
			}

			entry.Intervals.resize(static_cast<std::size_t>(groupFrameCount));
			for (std::size_t i = 0; i < entry.Intervals.size(); ++i)
			{
				const float interval = ReadF32(bytes.data() + offset + i * 4);
				if (!std::isfinite(interval))
				{
					throw AssetException{fmt::format("Sprite group {} has non-finite interval at frame {}", entryIndex, i)};
				}

				if (interval <= 0.0f || (i > 0 && interval < entry.Intervals[i - 1]))
				{
					throw AssetException{fmt::format("Sprite group {} has invalid interval {} at frame {}", entryIndex, interval, i)};
				}

				entry.Intervals[i] = interval;
			}
			offset += intervalBytes;

			entry.Frames.reserve(static_cast<std::size_t>(groupFrameCount));
			for (std::int32_t frameIndex = 0; frameIndex < groupFrameCount; ++frameIndex)
			{
				entry.Frames.push_back(ReadFrame(bytes, offset, document.MaxWidth, document.MaxHeight,
					static_cast<std::size_t>(entryIndex), static_cast<std::size_t>(frameIndex)));
			}
		}

		document.Entries.push_back(std::move(entry));
	}

	if (offset < bytes.size())
	{
		document.TrailingData.assign(bytes.begin() + offset, bytes.end());
	}

	return document;
}

std::vector<std::byte> SerializeSpriteDocument(const SpriteDocument& document)
{
	std::string validationError;
	if (!document.Validate(&validationError))
	{
		throw AssetException{fmt::format("Cannot save sprite: {}", validationError)};
	}

	std::vector<std::byte> out;
	out.reserve(HeaderSize + 2 + MaxPaletteColors * 3 + 64);

	AppendBytes(out, "IDSP", IdentSize);
	AppendI32(out, VersionHalfLife);
	AppendI32(out, static_cast<std::int32_t>(document.Type));
	AppendI32(out, static_cast<std::int32_t>(document.Format));
	AppendF32(out, document.BoundingRadius);
	AppendI32(out, document.MaxWidth);
	AppendI32(out, document.MaxHeight);
	AppendI32(out, static_cast<std::int32_t>(document.Entries.size()));
	AppendF32(out, document.BeamLength);
	AppendI32(out, static_cast<std::int32_t>(document.Sync));

	AppendU16(out, static_cast<std::uint16_t>(document.Palette.ColorCount));
	for (int i = 0; i < document.Palette.ColorCount; ++i)
	{
		const auto& color = document.Palette.Colors[i];
		out.push_back(static_cast<std::byte>(color.R));
		out.push_back(static_cast<std::byte>(color.G));
		out.push_back(static_cast<std::byte>(color.B));
	}

	auto appendFrame = [&](const SpriteFrame& frame)
	{
		AppendI32(out, frame.OriginX);
		AppendI32(out, frame.OriginY);
		AppendI32(out, frame.Width);
		AppendI32(out, frame.Height);
		AppendBytes(out, frame.Pixels.data(), frame.Pixels.size());
	};

	for (const auto& entry : document.Entries)
	{
		AppendI32(out, static_cast<std::int32_t>(entry.Type));

		if (entry.Type == FrameType::Single)
		{
			appendFrame(entry.SingleFrame);
		}
		else
		{
			AppendI32(out, static_cast<std::int32_t>(entry.Frames.size()));
			for (float interval : entry.Intervals)
			{
				AppendF32(out, interval);
			}

			for (const auto& frame : entry.Frames)
			{
				appendFrame(frame);
			}
		}
	}

	out.insert(out.end(), document.TrailingData.begin(), document.TrailingData.end());
	return out;
}

void SaveSpriteDocument(const std::filesystem::path& fileName, const SpriteDocument& document)
{
	const auto bytes = SerializeSpriteDocument(document);
	const std::filesystem::path temporaryPath = fileName.string() + ".tmp";

	QFile file{QString::fromStdString(temporaryPath.string())};
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		throw AssetException{fmt::format("Unable to open temporary sprite file {} for writing: {}", temporaryPath, file.errorString().toStdString())};
	}

	if (file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()))
	{
		file.remove();
		throw AssetException{fmt::format("Unable to write temporary sprite file {}: {}", temporaryPath, file.errorString().toStdString())};
	}

	file.close();

	std::error_code error;
	std::filesystem::rename(temporaryPath, fileName, error);
	if (error)
	{
		std::filesystem::remove(temporaryPath);
		throw AssetException{fmt::format("Unable to replace sprite file {}: {}", fileName, error.message())};
	}
}
}
