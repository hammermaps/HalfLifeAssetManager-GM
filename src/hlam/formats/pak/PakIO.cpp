#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/std.h>
#include <QFile>

#include "application/AssetIO.hpp"
#include "formats/pak/PakIO.hpp"

namespace pak
{
namespace
{
constexpr std::uint32_t ExtendedMagic = 0x4B505850u; // "PXPK" little-endian
constexpr std::uint32_t StandardMagic = 0x4B434150u; // "PACK" little-endian

std::uint16_t ReadU16(const std::byte* data)
{
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
	return static_cast<std::uint16_t>(bytes[0] | (static_cast<std::uint16_t>(bytes[1]) << 8));
}

std::uint32_t ReadU32(const std::byte* data)
{
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
	return static_cast<std::uint32_t>(bytes[0])
		| (static_cast<std::uint32_t>(bytes[1]) << 8)
		| (static_cast<std::uint32_t>(bytes[2]) << 16)
		| (static_cast<std::uint32_t>(bytes[3]) << 24);
}

std::uint64_t ReadU64(const std::byte* data)
{
	return static_cast<std::uint64_t>(ReadU32(data))
		| (static_cast<std::uint64_t>(ReadU32(data + 4)) << 32);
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

void AppendU64(std::vector<std::byte>& out, std::uint64_t value)
{
	AppendU32(out, static_cast<std::uint32_t>(value));
	AppendU32(out, static_cast<std::uint32_t>(value >> 32));
}

void AppendBytes(std::vector<std::byte>& out, const void* data, std::size_t size)
{
	const auto* bytes = reinterpret_cast<const std::byte*>(data);
	out.insert(out.end(), bytes, bytes + size);
}

void WriteU32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value)
{
	for (int i = 0; i < 4; ++i)
	{
		out[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
	}
}

void WriteU64(std::vector<std::byte>& out, std::size_t offset, std::uint64_t value)
{
	WriteU32(out, offset, static_cast<std::uint32_t>(value));
	WriteU32(out, offset + 4, static_cast<std::uint32_t>(value >> 32));
}

bool HasRange(std::uint64_t offset, std::uint64_t length, std::uint64_t total)
{
	return offset <= total && length <= total - offset;
}

std::vector<std::byte> ReadRange(FILE* file, std::uint64_t offset, std::uint64_t length,
	const std::filesystem::path& fileName)
{
	if (length > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
	{
		throw AssetException{fmt::format("Entry in '{}' is too large", fileName)};
	}

	std::vector<std::byte> result(static_cast<std::size_t>(length));
	if (length == 0)
	{
		return result;
	}

	if (std::fseek(file, static_cast<long>(offset), SEEK_SET) != 0)
	{
		throw AssetException{fmt::format("Unable to seek to offset {} in '{}'", offset, fileName)};
	}

	if (std::fread(result.data(), 1, result.size(), file) != result.size())
	{
		throw AssetException{fmt::format("Truncated data at offset {} in '{}'", offset, fileName)};
	}

	return result;
}

std::uint64_t GetFileSize(FILE* file, const std::filesystem::path& fileName)
{
	if (std::fseek(file, 0, SEEK_END) != 0)
	{
		throw AssetException{fmt::format("Unable to seek in '{}'", fileName)};
	}

	const long size = std::ftell(file);
	if (size < 0)
	{
		throw AssetException{fmt::format("Unable to determine size of '{}'", fileName)};
	}

	if (std::fseek(file, 0, SEEK_SET) != 0)
	{
		throw AssetException{fmt::format("Unable to rewind '{}'", fileName)};
	}

	return static_cast<std::uint64_t>(size);
}

bool HasMagic(FILE* file, const char* magic)
{
	if (!file)
	{
		return false;
	}

	const long original = std::ftell(file);
	if (original < 0)
	{
		return false;
	}

	char bytes[4];
	const bool match = std::fread(bytes, 1, 4, file) == 4 && std::memcmp(bytes, magic, 4) == 0;
	std::fseek(file, original, SEEK_SET);
	return match;
}

std::string FindNameTerminator(const std::byte* field, std::size_t fieldLength)
{
	const auto* bytes = reinterpret_cast<const char*>(field);
	const void* nul = std::memchr(bytes, 0, fieldLength);
	if (!nul)
	{
		return {};
	}

	return std::string{bytes, static_cast<std::size_t>(static_cast<const char*>(nul) - bytes)};
}

PakArchive LoadStandard(FILE* file, const std::filesystem::path& fileName, std::uint64_t fileSize)
{
	if (fileSize < StandardHeaderSize)
	{
		throw AssetException{fmt::format("PAK header is truncated ({} bytes, expected at least {})", fileSize, StandardHeaderSize)};
	}

	const auto header = ReadRange(file, 0, StandardHeaderSize, fileName);
	if (ReadU32(header.data()) != StandardMagic)
	{
		throw AssetException{fmt::format("'{}' is not a Quake PACK archive", fileName)};
	}

	const std::uint32_t directoryOffset = ReadU32(header.data() + 4);
	const std::uint32_t directoryLength = ReadU32(header.data() + 8);

	if (directoryLength % StandardEntrySize != 0)
	{
		throw AssetException{fmt::format("PAK directory size {} is not a multiple of {}", directoryLength, StandardEntrySize)};
	}

	if (!HasRange(directoryOffset, directoryLength, fileSize))
	{
		throw AssetException{fmt::format("PAK directory range (offset {}, length {}) exceeds file size {}", directoryOffset, directoryLength, fileSize)};
	}

	if (directoryOffset < StandardHeaderSize && directoryLength > 0)
	{
		throw AssetException{fmt::format("PAK directory offset {} overlaps the header", directoryOffset)};
	}

	const std::size_t entryCount = directoryLength / StandardEntrySize;
	if (directoryLength > 0 && entryCount > std::numeric_limits<std::uint32_t>::max())
	{
		throw AssetException{"PAK directory contains too many entries"};
	}

	const auto directory = ReadRange(file, directoryOffset, directoryLength, fileName);
	PakArchive archive;
	archive.Format = PakFormat::QuakePak;
	archive.Entries.reserve(entryCount);

	for (std::size_t i = 0; i < entryCount; ++i)
	{
		const std::byte* entryBytes = directory.data() + i * StandardEntrySize;
		const void* nul = std::memchr(entryBytes, 0, StandardNameFieldLength);
		if (!nul)
		{
			throw AssetException{fmt::format("PAK entry {} has a truncated or unterminated name", i)};
		}

		const std::string name = FindNameTerminator(entryBytes, StandardNameFieldLength);
		if (name.empty())
		{
			throw AssetException{fmt::format("PAK entry {} has an empty name", i)};
		}

		const std::uint32_t offset = ReadU32(entryBytes + 56);
		const std::uint32_t length = ReadU32(entryBytes + 60);

		if (!HasRange(offset, length, fileSize))
		{
			throw AssetException{fmt::format("PAK entry '{}' data range (offset {}, length {}) exceeds file size {}", name, offset, length, fileSize)};
		}

		PakEntry entry;
		entry.Path = name;
		entry.OriginalOffset = offset;
		entry.OriginalStoredSize = length;
		entry.OriginalUncompressedSize = length;
		entry.OriginalCompression = Compression::Stored;
		entry.Data = ReadRange(file, offset, length, fileName);
		entry.Crc32 = ComputeCrc32(entry.Data);
		entry.Type = ClassifyPakAsset(entry.Path);
		archive.Entries.push_back(std::move(entry));
	}

	return archive;
}

PakArchive LoadExtended(FILE* file, const std::filesystem::path& fileName, std::uint64_t fileSize)
{
	if (fileSize < ExtendedHeaderSize)
	{
		throw AssetException{fmt::format("PXPK header is truncated ({} bytes, expected at least {})", fileSize, ExtendedHeaderSize)};
	}

	const auto header = ReadRange(file, 0, ExtendedHeaderSize, fileName);
	if (ReadU32(header.data()) != ExtendedMagic)
	{
		throw AssetException{fmt::format("'{}' is not a PrimeXT PXPK archive", fileName)};
	}

	const std::uint16_t version = ReadU16(header.data() + 4);
	const std::uint16_t headerSize = ReadU16(header.data() + 6);
	if (version != ExtendedVersion)
	{
		throw AssetException{fmt::format("Unsupported PXPK version {} (expected {})", version, ExtendedVersion)};
	}

	if (headerSize != ExtendedHeaderSizeField || headerSize > fileSize)
	{
		throw AssetException{fmt::format("Invalid PXPK header size {} (expected {})", headerSize, ExtendedHeaderSizeField)};
	}

	const std::uint32_t flags = ReadU32(header.data() + 8);
	if (flags != 0)
	{
		throw AssetException{fmt::format("Unsupported PXPK header flags 0x{:08X}", flags)};
	}

	const std::uint32_t entryCount = ReadU32(header.data() + 12);
	const std::uint64_t directoryOffset = ReadU64(header.data() + 16);
	const std::uint64_t directorySize = ReadU64(header.data() + 24);
	const std::uint32_t directoryCrc = ReadU32(header.data() + 32);

	if (ReadU32(header.data() + 36) != 0 || ReadU64(header.data() + 40) != 0
		|| ReadU64(header.data() + 48) != 0 || ReadU64(header.data() + 56) != 0)
	{
		throw AssetException{"PXPK reserved header fields are not zero"};
	}

	if (directoryOffset < ExtendedHeaderSize || !HasRange(directoryOffset, directorySize, fileSize))
	{
		throw AssetException{fmt::format("PXPK directory range (offset {}, size {}) is outside file size {}", directoryOffset, directorySize, fileSize)};
	}

	if (entryCount > 0 && static_cast<std::uint64_t>(entryCount) * (ExtendedEntryHeaderSize + 1) > directorySize)
	{
		throw AssetException{fmt::format("PXPK header declares {} entries that cannot fit into the directory ({} bytes)", entryCount, directorySize)};
	}

	const auto directory = ReadRange(file, directoryOffset, directorySize, fileName);
	if (ComputeCrc32(directory) != directoryCrc)
	{
		throw AssetException{"PXPK directory CRC32 mismatch"};
	}

	PakArchive archive;
	archive.Format = PakFormat::PrimeXtPak;
	archive.Entries.reserve(entryCount);

	std::size_t cursor = 0;
	for (std::uint32_t i = 0; i < entryCount; ++i)
	{
		if (!HasRange(cursor, ExtendedEntryHeaderSize, directory.size()))
		{
			throw AssetException{fmt::format("PXPK directory entry {} header is truncated", i)};
		}

		const std::byte* entryHeader = directory.data() + cursor;
		const std::uint32_t entryFlags = ReadU32(entryHeader + 0);
		const std::uint32_t method = ReadU32(entryHeader + 4);
		const std::uint32_t assetTypeValue = ReadU32(entryHeader + 8);
		const std::uint32_t crc = ReadU32(entryHeader + 12);
		const std::uint64_t dataOffset = ReadU64(entryHeader + 16);
		const std::uint64_t compressedSize = ReadU64(entryHeader + 24);
		const std::uint64_t uncompressedSize = ReadU64(entryHeader + 32);
		const std::uint32_t nameLength = ReadU32(entryHeader + 40);
		const std::uint32_t entryReserved = ReadU32(entryHeader + 44);

		if (entryFlags != 0 || entryReserved != 0)
		{
			throw AssetException{fmt::format("PXPK entry {} reserved fields are not zero", i)};
		}

		Compression compression;
		if (method == static_cast<std::uint32_t>(Compression::Stored))
		{
			compression = Compression::Stored;
		}
		else if (method == static_cast<std::uint32_t>(Compression::Zlib))
		{
			compression = Compression::Zlib;
		}
		else
		{
			throw AssetException{fmt::format("PXPK entry {} uses unsupported compression method {}", i, method)};
		}

		AssetType type;
		if (!AssetTypeFromUInt(assetTypeValue, type))
		{
			throw AssetException{fmt::format("PXPK entry {} has invalid asset type {}", i, assetTypeValue)};
		}

		if (nameLength == 0 || nameLength > ExtendedMaxPathLength)
		{
			throw AssetException{fmt::format("PXPK entry {} has invalid path length {}", i, nameLength)};
		}

		cursor += ExtendedEntryHeaderSize;
		if (!HasRange(cursor, nameLength, directory.size()))
		{
			throw AssetException{fmt::format("PXPK entry {} path is truncated", i)};
		}

		const auto* nameBytes = reinterpret_cast<const char*>(directory.data() + cursor);
		if (std::memchr(nameBytes, 0, nameLength) != nullptr)
		{
			throw AssetException{fmt::format("PXPK entry {} path contains a NUL byte", i)};
		}

		std::string name{nameBytes, nameLength};
		cursor += nameLength;

		if (!HasRange(dataOffset, compressedSize, fileSize))
		{
			throw AssetException{fmt::format("PXPK entry '{}' data range (offset {}, compressed size {}) exceeds file size {}", name, dataOffset, compressedSize, fileSize)};
		}

		if (dataOffset < ExtendedHeaderSize)
		{
			throw AssetException{fmt::format("PXPK entry '{}' data overlaps the header", name)};
		}

		if (compression == Compression::Stored && compressedSize != uncompressedSize)
		{
			throw AssetException{fmt::format("PXPK stored entry '{}' has mismatched compressed/uncompressed sizes", name)};
		}

		constexpr std::uint64_t maxExtendedEntrySize = 1ULL << 30; // 1 GiB safety limit
		if (uncompressedSize > maxExtendedEntrySize || uncompressedSize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
		{
			throw AssetException{fmt::format("PXPK entry '{}' is too large ({} bytes)", name, uncompressedSize)};
		}

		const auto storedData = ReadRange(file, dataOffset, compressedSize, fileName);
		std::vector<std::byte> data;

		if (compression == Compression::Stored)
		{
			data = storedData;
		}
		else
		{
			std::string decompressError;
			if (!DecompressZlib(storedData, static_cast<std::size_t>(uncompressedSize), data, &decompressError))
			{
				throw AssetException{fmt::format("PXPK entry '{}': {}", name, decompressError)};
			}
		}

		if (ComputeCrc32(data) != crc)
		{
			throw AssetException{fmt::format("PXPK entry '{}' CRC32 mismatch", name)};
		}

		PakEntry entry;
		entry.Path = std::move(name);
		entry.OriginalOffset = dataOffset;
		entry.OriginalStoredSize = compressedSize;
		entry.OriginalUncompressedSize = uncompressedSize;
		entry.OriginalCompression = compression;
		entry.Crc32 = crc;
		entry.Type = type;
		entry.Data = std::move(data);
		archive.Entries.push_back(std::move(entry));
	}

	if (cursor != directory.size())
	{
		throw AssetException{fmt::format("PXPK directory has {} trailing byte(s)", directory.size() - cursor)};
	}

	return archive;
}

void ValidateForSave(const PakArchive& archive, const PakSaveOptions& options)
{
	if (archive.Format == PakFormat::QuakePak)
	{
		if (archive.Entries.size() > (std::numeric_limits<std::uint32_t>::max() / StandardEntrySize))
		{
			throw AssetException{"Too many entries for a standard PAK directory"};
		}

		for (const auto& entry : archive.Entries)
		{
			if (entry.Path.empty())
			{
				throw AssetException{"PAK entry has an empty path"};
			}

			if (entry.Path.find('\0') != std::string::npos)
			{
				throw AssetException{"PAK entry path contains a NUL byte"};
			}

			if (entry.Path.size() > StandardMaxPathLength)
			{
				throw AssetException{fmt::format("PAK entry path '{}' exceeds {} bytes", entry.Path, StandardMaxPathLength)};
			}

			if (entry.Data.size() > std::numeric_limits<std::uint32_t>::max())
			{
				throw AssetException{fmt::format("PAK entry '{}' exceeds the 32-bit standard PAK size limit", entry.Path)};
			}
		}
	}
	else
	{
		if (archive.Entries.size() > std::numeric_limits<std::uint32_t>::max())
		{
			throw AssetException{"Too many entries for a PXPK directory"};
		}

		if (options.CompressionLevel < 0 || options.CompressionLevel > 9)
		{
			throw AssetException{"PXPK compression level must be between 0 and 9"};
		}

		for (const auto& entry : archive.Entries)
		{
			if (entry.Path.empty() || entry.Path.size() > ExtendedMaxPathLength)
			{
				throw AssetException{fmt::format("PXPK entry path length is invalid (1..{} bytes required)", ExtendedMaxPathLength)};
			}

			if (entry.Path.find('\0') != std::string::npos)
			{
				throw AssetException{"PXPK entry path contains a NUL byte"};
			}

			if (static_cast<std::uint32_t>(entry.Type) > static_cast<std::uint32_t>(AssetType::Binary))
			{
				throw AssetException{fmt::format("PXPK entry '{}' has an invalid asset type", entry.Path)};
			}
		}
	}
}

std::vector<std::byte> SerializeStandard(const PakArchive& archive)
{
	std::vector<std::byte> output;
	std::size_t dataSize = 0;
	for (const auto& entry : archive.Entries)
	{
		dataSize += entry.Data.size();
	}
	output.reserve(StandardHeaderSize + dataSize + archive.Entries.size() * StandardEntrySize);

	AppendBytes(output, "PACK", 4);
	AppendU32(output, 0);
	AppendU32(output, 0);

	std::vector<std::uint64_t> dataOffsets;
	dataOffsets.reserve(archive.Entries.size());

	for (const auto& entry : archive.Entries)
	{
		if (output.size() > std::numeric_limits<std::uint32_t>::max())
		{
			throw AssetException{"Standard PAK exceeds the 32-bit offset limit"};
		}
		dataOffsets.push_back(output.size());
		AppendBytes(output, entry.Data.data(), entry.Data.size());
	}

	if (output.size() > std::numeric_limits<std::uint32_t>::max())
	{
		throw AssetException{"Standard PAK exceeds the 32-bit offset limit"};
	}

	const std::size_t directoryOffset = output.size();
	const std::size_t directoryLength = archive.Entries.size() * StandardEntrySize;

	if (directoryOffset > std::numeric_limits<std::uint32_t>::max()
		|| directoryLength > std::numeric_limits<std::uint32_t>::max())
	{
		throw AssetException{"Standard PAK directory exceeds the 32-bit offset limit"};
	}

	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		const auto& entry = archive.Entries[i];
		const std::uint64_t entryOffset = dataOffsets[i];
		std::array<char, StandardNameFieldLength> nameField{};
		std::memcpy(nameField.data(), entry.Path.data(), entry.Path.size());
		AppendBytes(output, nameField.data(), nameField.size());
		AppendU32(output, static_cast<std::uint32_t>(entryOffset));
		AppendU32(output, static_cast<std::uint32_t>(entry.Data.size()));
	}

	WriteU32(output, 4, static_cast<std::uint32_t>(directoryOffset));
	WriteU32(output, 8, static_cast<std::uint32_t>(directoryLength));
	return output;
}

std::vector<std::byte> SerializeExtended(const PakArchive& archive, const PakSaveOptions& options)
{
	std::vector<std::byte> output(ExtendedHeaderSize, std::byte{0});
	AppendBytes(output, "PXPK", 4);

	struct PendingEntry
	{
		std::uint32_t flags = 0;
		std::uint32_t method = 0;
		std::uint32_t type = 0;
		std::uint32_t crc = 0;
		std::uint64_t offset = 0;
		std::uint64_t compressedSize = 0;
		std::uint64_t uncompressedSize = 0;
		std::string name;
	};

	std::vector<PendingEntry> entries;
	entries.reserve(archive.Entries.size());

	for (const auto& entry : archive.Entries)
	{
		PendingEntry pending;
		pending.type = static_cast<std::uint32_t>(entry.Type);
		pending.crc = ComputeCrc32(entry.Data);
		pending.offset = output.size();
		pending.uncompressedSize = entry.Data.size();
		pending.name = entry.Path;

		std::vector<std::byte> storedData;
		Compression method = Compression::Stored;

		if (options.CompressEntries && !entry.Data.empty())
		{
			std::string compressionError;
			std::vector<std::byte> compressed;
			if (!CompressZlib(entry.Data, options.CompressionLevel, compressed, &compressionError))
			{
				throw AssetException{fmt::format("Unable to compress PXPK entry '{}': {}", entry.Path, compressionError)};
			}

			if (compressed.size() < entry.Data.size())
			{
				storedData = std::move(compressed);
				method = Compression::Zlib;
			}
		}

		if (method == Compression::Stored)
		{
			storedData = entry.Data;
		}

		pending.method = static_cast<std::uint32_t>(method);
		pending.compressedSize = storedData.size();
		AppendBytes(output, storedData.data(), storedData.size());
		entries.push_back(std::move(pending));
	}

	const std::size_t directoryOffset = output.size();
	std::vector<std::byte> directory;

	for (const auto& pending : entries)
	{
		AppendU32(directory, pending.flags);
		AppendU32(directory, pending.method);
		AppendU32(directory, pending.type);
		AppendU32(directory, pending.crc);
		AppendU64(directory, pending.offset);
		AppendU64(directory, pending.compressedSize);
		AppendU64(directory, pending.uncompressedSize);
		AppendU32(directory, static_cast<std::uint32_t>(pending.name.size()));
		AppendU32(directory, 0);
		AppendBytes(directory, pending.name.data(), pending.name.size());
	}

	const std::uint32_t directoryCrc = ComputeCrc32(directory);
	AppendBytes(output, directory.data(), directory.size());

	// Header fields.
	WriteU32(output, 0, ExtendedMagic);
	output[4] = static_cast<std::byte>(ExtendedVersion & 0xFF);
	output[5] = static_cast<std::byte>((ExtendedVersion >> 8) & 0xFF);
	output[6] = static_cast<std::byte>(ExtendedHeaderSizeField & 0xFF);
	output[7] = static_cast<std::byte>((ExtendedHeaderSizeField >> 8) & 0xFF);
	// flags at 8 is zero
	WriteU32(output, 12, static_cast<std::uint32_t>(entries.size()));
	WriteU64(output, 16, directoryOffset);
	WriteU64(output, 24, directory.size());
	WriteU32(output, 32, directoryCrc);
	// reserved fields at 36..63 remain zero

	return output;
}
}

bool IsStandardPakFile(FILE* file)
{
	return HasMagic(file, "PACK");
}

bool IsExtendedPakFile(FILE* file)
{
	return HasMagic(file, "PXPK");
}

bool IsPakFile(FILE* file)
{
	return IsStandardPakFile(file) || IsExtendedPakFile(file);
}

PakArchive LoadPakArchive(const std::filesystem::path& fileName, FILE* file)
{
	if (!file)
	{
		throw AssetException{fmt::format("Unable to open package file '{}'", fileName)};
	}

	const std::uint64_t fileSize = GetFileSize(file, fileName);
	if (fileSize < 4)
	{
		throw AssetException{fmt::format("Package file '{}' is too small", fileName)};
	}

	char ident[4];
	if (std::fread(ident, 1, 4, file) != 4)
	{
		throw AssetException{fmt::format("Unable to read package signature from '{}'", fileName)};
	}
	std::fseek(file, 0, SEEK_SET);

	if (std::memcmp(ident, "PACK", 4) == 0)
	{
		return LoadStandard(file, fileName, fileSize);
	}

	if (std::memcmp(ident, "PXPK", 4) == 0)
	{
		return LoadExtended(file, fileName, fileSize);
	}

	throw AssetException{fmt::format("'{}' is not a supported PACK or PXPK archive", fileName)};
}

std::vector<std::byte> SerializePakArchive(const PakArchive& archive, const PakSaveOptions& options)
{
	ValidateForSave(archive, options);

	if (archive.Format == PakFormat::QuakePak)
	{
		return SerializeStandard(archive);
	}

	return SerializeExtended(archive, options);
}

void SavePakArchive(const std::filesystem::path& fileName, const PakArchive& archive,
	const PakSaveOptions& options)
{
	const auto bytes = SerializePakArchive(archive, options);
	const std::filesystem::path temporaryPath = fileName.string() + ".tmp";

	QFile file{QString::fromStdString(temporaryPath.string())};
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		throw AssetException{fmt::format("Unable to open temporary package file '{}' for writing: {}", temporaryPath, file.errorString().toStdString())};
	}

	if (file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()))
	{
		file.remove();
		throw AssetException{fmt::format("Unable to write temporary package file '{}': {}", temporaryPath, file.errorString().toStdString())};
	}

	file.close();

	std::error_code error;
	std::filesystem::rename(temporaryPath, fileName, error);
	if (error)
	{
		std::filesystem::remove(temporaryPath);
		throw AssetException{fmt::format("Unable to replace package file '{}': {}", fileName, error.message())};
	}
}

void CreateEmptyPakArchive(const std::filesystem::path& fileName, PakFormat format)
{
	PakArchive archive;
	archive.Format = format;
	SavePakArchive(fileName, archive);
}
}
