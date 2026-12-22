#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/std.h>

#include "application/AssetIO.hpp"
#include "formats/wad/WadIO.hpp"
#include "utility/IOUtils.hpp"

namespace wad
{
namespace
{
constexpr std::size_t HeaderSize = 12;
constexpr std::size_t DirectoryEntrySize = 32;
constexpr std::size_t MipHeaderSize = 40;
constexpr std::size_t PaletteSizeInBytes = 256 * 3;

std::uint16_t ReadU16(const std::byte* data)
{
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
	return static_cast<std::uint16_t>(bytes[0] | (static_cast<std::uint16_t>(bytes[1]) << 8));
}

std::int32_t ReadI32(const std::byte* data)
{
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
	const std::uint32_t value = static_cast<std::uint32_t>(bytes[0])
		| (static_cast<std::uint32_t>(bytes[1]) << 8)
		| (static_cast<std::uint32_t>(bytes[2]) << 16)
		| (static_cast<std::uint32_t>(bytes[3]) << 24);

	return static_cast<std::int32_t>(value);
}

std::uint32_t ReadU32(const std::byte* data)
{
	return static_cast<std::uint32_t>(ReadI32(data));
}

bool HasRange(std::size_t offset, std::size_t length, std::size_t totalSize)
{
	return offset <= totalSize && length <= totalSize - offset;
}

void AppendU16(std::vector<std::byte>& output, std::uint16_t value)
{
	output.push_back(static_cast<std::byte>(value & 0xFF));
	output.push_back(static_cast<std::byte>((value >> 8) & 0xFF));
}

void AppendU32(std::vector<std::byte>& output, std::uint32_t value)
{
	for (int i = 0; i < 4; ++i)
	{
		output.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFF));
	}
}

void PatchI32(std::vector<std::byte>& output, std::size_t offset, std::int32_t value)
{
	const auto unsignedValue = static_cast<std::uint32_t>(value);

	for (int i = 0; i < 4; ++i)
	{
		output[offset + i] = static_cast<std::byte>((unsignedValue >> (8 * i)) & 0xFF);
	}
}

std::string ReadName(const std::byte* data, std::size_t length)
{
	std::size_t actualLength = 0;

	while (actualLength < length && data[actualLength] != std::byte{0})
	{
		++actualLength;
	}

	return std::string{reinterpret_cast<const char*>(data), actualLength};
}

bool TryDecodeMiptex(const std::vector<std::byte>& data, WadTexture& texture, std::string& error)
{
	if (data.size() < MipHeaderSize)
	{
		error = fmt::format("Miptex header is truncated ({} bytes, expected at least {})", data.size(), MipHeaderSize);
		return false;
	}

	const auto* bytes = data.data();
	const std::string internalName = ReadName(bytes, LumpNameLength);
	const std::uint32_t width = ReadU32(bytes + 16);
	const std::uint32_t height = ReadU32(bytes + 20);

	std::array<std::uint32_t, MipLevelCount> offsets{};
	for (int level = 0; level < MipLevelCount; ++level)
	{
		offsets[level] = ReadU32(bytes + 24 + level * 4);
	}

	if (width == 0 || height == 0 || width > 4096 || height > 4096)
	{
		error = fmt::format("Miptex has invalid dimensions {}x{}", width, height);
		return false;
	}

	std::array<std::size_t, MipLevelCount> sizes{};

	for (int level = 0; level < MipLevelCount; ++level)
	{
		const std::uint32_t levelWidth = width >> level;
		const std::uint32_t levelHeight = height >> level;

		if (levelWidth == 0 || levelHeight == 0)
		{
			error = fmt::format("Miptex dimensions {}x{} cannot provide all four mip levels", width, height);
			return false;
		}

		sizes[level] = static_cast<std::size_t>(levelWidth) * static_cast<std::size_t>(levelHeight);

		if (offsets[level] > data.size() || !HasRange(offsets[level], sizes[level], data.size()))
		{
			error = fmt::format("Mip level {} range (offset {}, size {}) is outside the lump data ({} bytes)",
				level, offsets[level], sizes[level], data.size());
			return false;
		}
	}

	const std::size_t paletteOffset = static_cast<std::size_t>(offsets[3]) + sizes[3];

	if (!HasRange(paletteOffset, sizeof(std::uint16_t) + PaletteSizeInBytes, data.size()))
	{
		error = fmt::format("Palette range (offset {}, expected {} bytes) is outside the lump data ({} bytes)",
			paletteOffset, sizeof(std::uint16_t) + PaletteSizeInBytes, data.size());
		return false;
	}

	const std::uint16_t paletteColors = ReadU16(bytes + paletteOffset);

	if (paletteColors != 256)
	{
		error = fmt::format("Unsupported palette size {} (expected 256)", paletteColors);
		return false;
	}

	texture.Name = internalName;
	texture.Width = static_cast<int>(width);
	texture.Height = static_cast<int>(height);

	for (int level = 0; level < MipLevelCount; ++level)
	{
		texture.Mipmaps[level].resize(sizes[level]);
		std::memcpy(texture.Mipmaps[level].data(), bytes + offsets[level], sizes[level]);
	}

	static_assert(sizeof(graphics::RGBPalette) == PaletteSizeInBytes);
	std::memcpy(texture.Palette.AsByteArray(), bytes + paletteOffset + sizeof(std::uint16_t), PaletteSizeInBytes);

	return true;
}

std::vector<std::byte> EncodeMiptex(const WadLump& lump)
{
	if (!lump.Texture)
	{
		throw AssetException("Internal error: missing texture data");
	}

	const auto& texture = *lump.Texture;

	const std::string& internalName = texture.Name.empty() ? lump.Name : texture.Name;

	if (internalName.size() > LumpNameLength)
	{
		throw AssetException(fmt::format("Unable to save WAD: texture \"{}\" has an internal name longer than {} bytes",
			lump.Name, LumpNameLength));
	}

	if (texture.Width <= 0 || texture.Height <= 0)
	{
		throw AssetException(fmt::format("Unable to save WAD: texture \"{}\" has invalid dimensions {}x{}",
			lump.Name, texture.Width, texture.Height));
	}

	std::array<std::size_t, MipLevelCount> mipSizes{};

	for (int level = 0; level < MipLevelCount; ++level)
	{
		const int levelWidth = texture.Width >> level;
		const int levelHeight = texture.Height >> level;

		if (levelWidth <= 0 || levelHeight <= 0)
		{
			throw AssetException(fmt::format("Unable to save WAD: texture \"{}\" is too small for four mip levels",
				lump.Name));
		}

		mipSizes[level] = static_cast<std::size_t>(levelWidth) * static_cast<std::size_t>(levelHeight);

		if (texture.Mipmaps[level].size() != mipSizes[level])
		{
			throw AssetException(fmt::format("Unable to save WAD: texture \"{}\" mip level {} has {} bytes, expected {}",
				lump.Name, level, texture.Mipmaps[level].size(), mipSizes[level]));
		}
	}

	std::vector<std::byte> data;
	data.resize(MipHeaderSize, std::byte{0});

	{
		const std::size_t nameOffset = 0;
		std::memcpy(data.data() + nameOffset, internalName.data(), internalName.size());
	}

	const std::array<std::uint32_t, MipLevelCount> offsets = [&]()
	{
		std::array<std::uint32_t, MipLevelCount> result{};
		result[0] = static_cast<std::uint32_t>(MipHeaderSize);

		for (int level = 1; level < MipLevelCount; ++level)
		{
			result[level] = result[level - 1] + static_cast<std::uint32_t>(mipSizes[level - 1]);
		}

		return result;
	}();

	PatchI32(data, 16, texture.Width);
	PatchI32(data, 20, texture.Height);

	for (int level = 0; level < MipLevelCount; ++level)
	{
		PatchI32(data, 24 + level * 4, static_cast<std::int32_t>(offsets[level]));
	}

	for (int level = 0; level < MipLevelCount; ++level)
	{
		if (data.size() != offsets[level])
		{
			throw AssetException("Internal error: miptex offset calculation is inconsistent");
		}

		const std::size_t start = data.size();
		data.resize(start + mipSizes[level]);
		std::memcpy(data.data() + start, texture.Mipmaps[level].data(), mipSizes[level]);
	}

	AppendU16(data, 256);

	{
		const std::size_t paletteOffset = data.size();
		data.resize(paletteOffset + PaletteSizeInBytes);
		std::memcpy(data.data() + paletteOffset, texture.Palette.AsByteArray(), PaletteSizeInBytes);
	}

	// WAD tools (notably Wally) expect each lump to end on a 4-byte boundary.
	while ((data.size() & 3) != 0)
	{
		data.push_back(std::byte{0});
	}

	return data;
}

void AppendLumpData(std::vector<std::byte>& output, const std::vector<std::byte>& data)
{
	const std::size_t offset = output.size();
	output.resize(offset + data.size());

	if (!data.empty())
	{
		std::memcpy(output.data() + offset, data.data(), data.size());
	}
}

void WriteFileAtomically(const std::filesystem::path& fileName, const std::vector<std::byte>& data)
{
	if (fileName.empty())
	{
		throw AssetException("Empty filename provided");
	}

	std::filesystem::path temporaryName = fileName;
	temporaryName += ".tmp";

	{
		FILE* file = utf8_fopen(temporaryName.u8string().c_str(), "wb");

		if (!file)
		{
			throw AssetException(fmt::format("Could not open temporary WAD file \"{}\" for writing", temporaryName));
		}

		const bool writeOk = data.empty()
			|| std::fwrite(data.data(), sizeof(std::byte), data.size(), file) == data.size();
		const bool closeOk = std::fclose(file) == 0;

		if (!writeOk || !closeOk)
		{
			std::error_code removeError;
			std::filesystem::remove(temporaryName, removeError);
			throw AssetException(fmt::format("Error while writing WAD file \"{}\"", fileName));
		}
	}

	std::error_code renameError;
	std::filesystem::rename(temporaryName, fileName, renameError);

	if (renameError)
	{
		// Windows' rename does not replace existing files atomically.
		std::error_code removeError;
		std::filesystem::remove(fileName, removeError);
		renameError.clear();
		std::filesystem::rename(temporaryName, fileName, renameError);
	}

	if (renameError)
	{
		std::error_code removeError;
		std::filesystem::remove(temporaryName, removeError);
		throw AssetException(fmt::format("Could not replace WAD file \"{}\": {}", fileName, renameError.message()));
	}
}
}

bool IsWadFile(FILE* file)
{
	if (!file)
	{
		return false;
	}

	if (std::fseek(file, 0, SEEK_SET) != 0)
	{
		return false;
	}

	char ident[4];

	if (std::fread(ident, sizeof(char), sizeof(ident), file) != sizeof(ident))
	{
		return false;
	}

	return std::memcmp(ident, "WAD2", 4) == 0 || std::memcmp(ident, "WAD3", 4) == 0;
}

bool IsWad3File(FILE* file)
{
	if (!file)
	{
		return false;
	}

	if (std::fseek(file, 0, SEEK_SET) != 0)
	{
		return false;
	}

	char ident[4];

	if (std::fread(ident, sizeof(char), sizeof(ident), file) != sizeof(ident))
	{
		return false;
	}

	return std::memcmp(ident, "WAD3", 4) == 0;
}

WadArchive LoadWadArchive(const std::filesystem::path& fileName, FILE* file)
{
	if (!file)
	{
		throw AssetException(fmt::format("Could not read WAD file \"{}\"", fileName));
	}

	auto [bufferOwner, fileSize] = ReadFileIntoBuffer(file);

	if (!bufferOwner)
	{
		throw AssetException(fmt::format("Error reading WAD file \"{}\"", fileName));
	}

	const std::byte* const buffer = bufferOwner.get();

	if (fileSize < HeaderSize)
	{
		throw AssetException(fmt::format("File \"{}\" is too small to be a WAD3 archive", fileName));
	}

	if (std::memcmp(buffer, "WAD2", 4) == 0)
	{
		throw AssetException(fmt::format("File \"{}\" is a WAD2 archive; only WAD3 archives are supported", fileName));
	}

	if (std::memcmp(buffer, "WAD3", 4) != 0)
	{
		throw AssetException(fmt::format("File \"{}\" is not a WAD3 archive (missing WAD3 header)", fileName));
	}

	const std::int32_t numLumps = ReadI32(buffer + 4);
	const std::int32_t infoTableOffset = ReadI32(buffer + 8);

	if (numLumps < 0)
	{
		throw AssetException(fmt::format("File \"{}\" has a negative lump count ({})", fileName, numLumps));
	}

	const std::size_t lumpCount = static_cast<std::size_t>(numLumps);
	const std::uint64_t directorySize64 = static_cast<std::uint64_t>(lumpCount) * DirectoryEntrySize;

	if (directorySize64 > std::numeric_limits<std::size_t>::max() || directorySize64 > fileSize)
	{
		throw AssetException(fmt::format("File \"{}\" has a corrupted directory ({} lumps)", fileName, numLumps));
	}

	const std::size_t directorySize = static_cast<std::size_t>(directorySize64);

	if (infoTableOffset < static_cast<std::int32_t>(HeaderSize)
		|| static_cast<std::size_t>(infoTableOffset) > fileSize
		|| !HasRange(static_cast<std::size_t>(infoTableOffset), directorySize, fileSize))
	{
		throw AssetException(fmt::format("File \"{}\" has a corrupted directory offset ({} with {} lumps)",
			fileName, infoTableOffset, numLumps));
	}

	WadArchive archive;

	struct Range
	{
		std::size_t Start = 0;
		std::size_t End = 0;
		std::string Name;
	};

	std::vector<Range> ranges;

	const std::size_t directoryOffset = static_cast<std::size_t>(infoTableOffset);
	const std::size_t directoryEnd = directoryOffset + directorySize;

	for (std::size_t i = 0; i < lumpCount; ++i)
	{
		const std::byte* const entry = buffer + directoryOffset + i * DirectoryEntrySize;

		WadLump lump;
		lump.Name = ReadName(entry + 16, LumpNameLength);
		lump.Type = static_cast<std::uint8_t>(entry[12]);
		lump.Attribs = static_cast<std::uint8_t>(entry[13]);

		const std::int32_t filePosition = ReadI32(entry + 0);
		const std::int32_t diskSize = ReadI32(entry + 4);
		const std::int32_t uncompressedSize = ReadI32(entry + 8);

		lump.OriginalSize = uncompressedSize > 0 ? uncompressedSize : 0;

		if (filePosition < 0 || diskSize < 0)
		{
			lump.Error = fmt::format("Invalid lump range (offset {}, size {})", filePosition, diskSize);
			archive.Warnings.push_back(fmt::format("Lump \"{}\": {}", lump.Name, lump.Error));
			archive.Lumps.push_back(std::move(lump));
			continue;
		}

		const std::size_t position = static_cast<std::size_t>(filePosition);
		const std::size_t size = static_cast<std::size_t>(diskSize);

		if (!HasRange(position, size, fileSize))
		{
			lump.Error = fmt::format("Lump data range (offset {}, size {}) is outside the file ({} bytes)",
				filePosition, diskSize, fileSize);
			archive.Warnings.push_back(fmt::format("Lump \"{}\": {}", lump.Name, lump.Error));
			archive.Lumps.push_back(std::move(lump));
			continue;
		}

		lump.RawData.assign(buffer + position, buffer + position + size);

		if (!lump.Name.empty())
		{
			for (const auto& range : ranges)
			{
				if (size > 0 && range.Start < position + size && position < range.End)
				{
					archive.Warnings.push_back(fmt::format(
						"Lump \"{}\" overlaps lump \"{}\" in the source file", lump.Name, range.Name));
				}
			}
		}

		if (size > 0)
		{
			if (position < directoryEnd && directoryOffset < position + size)
			{
				archive.Warnings.push_back(fmt::format("Lump \"{}\" overlaps the directory table", lump.Name));
			}

			ranges.push_back(Range{position, position + size, lump.Name});
		}

		if (lump.Type == TypeMipTexture)
		{
			if ((lump.Attribs & AttributeCompressed) != 0 || diskSize != uncompressedSize)
			{
				lump.Error = fmt::format(
					"Compressed miptex lumps are not editable (compressed size {}, uncompressed size {}); data is preserved",
					diskSize, uncompressedSize);
				archive.Warnings.push_back(fmt::format("Lump \"{}\": {}", lump.Name, lump.Error));
			}
			else
			{
				WadTexture texture;
				std::string decodeError;

				if (TryDecodeMiptex(lump.RawData, texture, decodeError))
				{
					lump.Texture = std::move(texture);
				}
				else
				{
					lump.Error = decodeError;
					archive.Warnings.push_back(fmt::format("Lump \"{}\": {}", lump.Name, lump.Error));
				}
			}
		}

		archive.Lumps.push_back(std::move(lump));
	}

	if (const auto duplicates = FindDuplicateLumpIndices(archive); !duplicates.empty())
	{
		std::string message = "Duplicate lump names found in the WAD:";

		for (const std::size_t index : duplicates)
		{
			message += fmt::format("\n  {}", archive.Lumps[index].Name);
		}

		archive.Warnings.push_back(std::move(message));
	}

	return archive;
}

void SaveWadArchive(const std::filesystem::path& fileName, const WadArchive& archive)
{
	if (archive.Lumps.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
	{
		throw AssetException("Too many lumps to save as a WAD3 archive");
	}

	struct EncodedLump
	{
		std::string Name;
		std::uint8_t Type = 0;
		std::uint8_t Attribs = 0;
		std::vector<std::byte> Data;
		std::int32_t UncompressedSize = 0;
	};

	std::vector<EncodedLump> encodedLumps;
	encodedLumps.reserve(archive.Lumps.size());

	for (const auto& lump : archive.Lumps)
	{
		if (lump.Name.size() > LumpNameLength)
		{
			throw AssetException(fmt::format("Unable to save WAD: lump name \"{}\" is longer than {} bytes",
				lump.Name, LumpNameLength));
		}

		if (lump.Texture && lump.Error.empty())
		{
			if (lump.Name.empty())
			{
				throw AssetException("Unable to save WAD: texture lumps must have a name");
			}

			EncodedLump encoded;
			encoded.Name = lump.Name;
			encoded.Type = TypeMipTexture;
			encoded.Attribs = lump.Attribs;
			encoded.Data = EncodeMiptex(lump);
			encoded.UncompressedSize = static_cast<std::int32_t>(encoded.Data.size());
			encodedLumps.push_back(std::move(encoded));
		}
		else
		{
			if (lump.RawData.empty() && !lump.Error.empty())
			{
				throw AssetException(fmt::format(
					"Unable to save WAD: lump \"{}\" could not be read and has no raw data to preserve; remove it first ({})",
					lump.Name, lump.Error));
			}

			EncodedLump encoded;
			encoded.Name = lump.Name;
			encoded.Type = lump.Type;
			encoded.Attribs = lump.Attribs;
			encoded.Data = lump.RawData;
			encoded.UncompressedSize = lump.OriginalSize > 0
				? lump.OriginalSize
				: static_cast<std::int32_t>(encoded.Data.size());
			encodedLumps.push_back(std::move(encoded));
		}
	}

	std::vector<std::byte> output;
	output.resize(HeaderSize, std::byte{0});

	output[0] = static_cast<std::byte>('W');
	output[1] = static_cast<std::byte>('A');
	output[2] = static_cast<std::byte>('D');
	output[3] = static_cast<std::byte>('3');
	PatchI32(output, 4, static_cast<std::int32_t>(encodedLumps.size()));
	PatchI32(output, 8, 0);

	struct DirectoryEntry
	{
		std::int32_t FilePosition = 0;
		std::int32_t DiskSize = 0;
		std::int32_t Size = 0;
		std::uint8_t Type = 0;
		std::uint8_t Attribs = 0;
		std::string Name;
	};

	std::vector<DirectoryEntry> directory;
	directory.reserve(encodedLumps.size());

	for (const auto& lump : encodedLumps)
	{
		while ((output.size() & 3) != 0)
		{
			output.push_back(std::byte{0});
		}

		if (output.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
		{
			throw AssetException("WAD file would exceed the 2 GiB WAD3 size limit");
		}

		const std::size_t offset = output.size();
		AppendLumpData(output, lump.Data);

		DirectoryEntry entry;
		entry.FilePosition = static_cast<std::int32_t>(offset);
		entry.DiskSize = static_cast<std::int32_t>(lump.Data.size());
		entry.Size = lump.UncompressedSize;
		entry.Type = lump.Type;
		entry.Attribs = lump.Attribs;
		entry.Name = lump.Name;
		directory.push_back(std::move(entry));
	}

	while ((output.size() & 3) != 0)
	{
		output.push_back(std::byte{0});
	}

	if (output.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
	{
		throw AssetException("WAD file would exceed the 2 GiB WAD3 size limit");
	}

	const std::size_t directoryOffset = output.size();
	PatchI32(output, 8, static_cast<std::int32_t>(directoryOffset));

	for (const auto& entry : directory)
	{
		const std::size_t start = output.size();
		output.resize(start + DirectoryEntrySize, std::byte{0});

		PatchI32(output, start + 0, entry.FilePosition);
		PatchI32(output, start + 4, entry.DiskSize);
		PatchI32(output, start + 8, entry.Size);
		output[start + 12] = static_cast<std::byte>(entry.Type);
		output[start + 13] = static_cast<std::byte>(entry.Attribs);
		output[start + 14] = std::byte{0};
		output[start + 15] = std::byte{0};

		if (entry.Name.size() > LumpNameLength)
		{
			throw AssetException(fmt::format("Unable to save WAD: lump name \"{}\" is longer than {} bytes",
				entry.Name, LumpNameLength));
		}

		if (!entry.Name.empty())
		{
			std::memcpy(output.data() + start + 16, entry.Name.data(), entry.Name.size());
		}
	}

	WriteFileAtomically(fileName, output);
}

void CreateEmptyWadArchive(const std::filesystem::path& fileName)
{
	WadArchive archive;
	SaveWadArchive(fileName, archive);
}
}
