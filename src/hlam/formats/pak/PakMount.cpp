#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <sys/types.h>
#endif

#include <fmt/format.h>
#include <fmt/std.h>

#include "application/AssetIO.hpp"
#include "formats/pak/PakMount.hpp"
#include "utility/IOUtils.hpp"

namespace pak
{
namespace
{
constexpr std::uint32_t ExtendedMagic = 0x4B505850u; // "PXPK"
constexpr std::uint32_t StandardMagic = 0x4B434150u; // "PACK"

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

bool HasRange(std::uint64_t offset, std::uint64_t length, std::uint64_t total)
{
	return offset <= total && length <= total - offset;
}

std::string LowerAscii(std::string_view value)
{
	std::string result;
	result.reserve(value.size());

	for (const unsigned char ch : value)
	{
		result.push_back(static_cast<char>(std::tolower(ch)));
	}

	return result;
}

std::string NormalizeLookupPath(std::string_view value)
{
	std::string result = NormalizePakPathForDisplay(value);

	while (!result.empty() && result.front() == '/')
	{
		result.erase(0, 1);
	}

	return result;
}

bool SeekAbsolute(std::FILE* file, std::uint64_t offset)
{
	if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
	{
		return false;
	}

#if defined(_WIN32)
	return _fseeki64(file, static_cast<__int64>(offset), SEEK_SET) == 0;
#else
	return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

std::int64_t TellAbsolute(std::FILE* file)
{
#if defined(_WIN32)
	return _ftelli64(file);
#else
	return static_cast<std::int64_t>(ftello(file));
#endif
}

bool SeekEnd(std::FILE* file)
{
#if defined(_WIN32)
	return _fseeki64(file, 0, SEEK_END) == 0;
#else
	return fseeko(file, 0, SEEK_END) == 0;
#endif
}

std::shared_ptr<std::FILE> OpenReadOnly(const std::filesystem::path& fileName)
{
	std::FILE* file = utf8_fopen(fileName.u8string().c_str(), "rb");
	if (!file)
	{
		return {};
	}

	return std::shared_ptr<std::FILE>{file, [](std::FILE* handle)
	{
		if (handle)
		{
			std::fclose(handle);
		}
	}};
}
}

std::uint64_t MountedArchive::GetFileLength(std::FILE* file, const std::filesystem::path& fileName)
{
	if (!file || !SeekEnd(file))
	{
		throw AssetException{fmt::format("Unable to seek in mounted archive '{}'", fileName)};
	}

	const std::int64_t length = TellAbsolute(file);
	if (length < 0)
	{
		throw AssetException{fmt::format("Unable to determine size of mounted archive '{}'", fileName)};
	}

	if (!SeekAbsolute(file, 0))
	{
		throw AssetException{fmt::format("Unable to rewind mounted archive '{}'", fileName)};
	}

	return static_cast<std::uint64_t>(length);
}

std::shared_ptr<MountedArchive> MountedArchive::Open(const std::filesystem::path& archivePath)
{
	std::shared_ptr<std::FILE> file = OpenReadOnly(archivePath);
	if (!file)
	{
		throw AssetException{fmt::format("Unable to open package '{}' for mounting", archivePath)};
	}

	auto archive = std::shared_ptr<MountedArchive>{new MountedArchive{}};
	archive->_archivePath = archivePath;
	archive->_file = std::move(file);
	archive->_fileSize = GetFileLength(archive->_file.get(), archivePath);

	std::error_code timeError;
	const auto writeTime = std::filesystem::last_write_time(archivePath, timeError);
	const auto writeTicks = timeError ? 0 : static_cast<std::uint64_t>(writeTime.time_since_epoch().count());
	archive->_cacheStamp = (writeTicks * 0x9E3779B185EBCA87ULL) ^ archive->_fileSize;

	if (archive->_fileSize < 4)
	{
		throw AssetException{fmt::format("Package '{}' is too small", archivePath)};
	}

	std::vector<std::byte> header(static_cast<std::size_t>(std::min<std::uint64_t>(archive->_fileSize, 64)));
	if (std::fread(header.data(), 1, header.size(), archive->_file.get()) != header.size())
	{
		throw AssetException{fmt::format("Unable to read package signature from '{}'", archivePath)};
	}

	std::vector<std::byte> directory;
	std::uint32_t entryCount = 0;

	if (header.size() >= 12 && ReadU32(header.data()) == StandardMagic)
	{
		if (archive->_fileSize < StandardHeaderSize)
		{
			throw AssetException{fmt::format("PAK header is truncated in '{}'", archivePath)};
		}

		archive->_format = PakFormat::QuakePak;
		const std::uint32_t directoryOffset = ReadU32(header.data() + 4);
		const std::uint32_t directoryLength = ReadU32(header.data() + 8);

		if (directoryLength % StandardEntrySize != 0)
		{
			throw AssetException{fmt::format("PAK directory length {} is not a multiple of {} in '{}'", directoryLength, StandardEntrySize, archivePath)};
		}

		if (!HasRange(directoryOffset, directoryLength, archive->_fileSize)
			|| (directoryOffset < StandardHeaderSize && directoryLength > 0))
		{
			throw AssetException{fmt::format("PAK directory range is invalid in '{}'", archivePath)};
		}

		entryCount = directoryLength / StandardEntrySize;
		directory.resize(directoryLength);
		if (directoryLength > 0)
		{
			if (!SeekAbsolute(archive->_file.get(), directoryOffset)
				|| std::fread(directory.data(), 1, directory.size(), archive->_file.get()) != directory.size())
			{
				throw AssetException{fmt::format("Unable to read PAK directory in '{}'", archivePath)};
			}
		}

		const std::size_t entryHeaderSize = StandardEntrySize;
		const std::size_t nameFieldLength = StandardNameFieldLength;
		const std::size_t nameOffset = 0;
		const std::size_t offsetField = 56;
		const std::size_t lengthField = 60;

		archive->_entries.reserve(entryCount);
		for (std::uint32_t i = 0; i < entryCount; ++i)
		{
			const std::byte* entryBytes = directory.data() + static_cast<std::size_t>(i) * entryHeaderSize;
			const auto* nameBytes = reinterpret_cast<const char*>(entryBytes + nameOffset);
			const void* nul = std::memchr(nameBytes, 0, nameFieldLength);
			if (!nul)
			{
				throw AssetException{fmt::format("PAK entry {} has a truncated name in '{}'", i, archivePath)};
			}

			const std::string originalName{nameBytes, static_cast<std::size_t>(static_cast<const char*>(nul) - nameBytes)};
			if (originalName.empty())
			{
				throw AssetException{fmt::format("PAK entry {} has an empty name in '{}'", i, archivePath)};
			}

			const std::uint32_t offset = ReadU32(entryBytes + offsetField);
			const std::uint32_t length = ReadU32(entryBytes + lengthField);
			if (!HasRange(offset, length, archive->_fileSize))
			{
				throw AssetException{fmt::format("PAK entry '{}' data range is outside '{}'", originalName, archivePath)};
			}

			MountedEntry entry;
			entry.OriginalPath = originalName;
			entry.Path = NormalizePakPathForDisplay(originalName);
			entry.Offset = offset;
			entry.StoredSize = length;
			entry.UncompressedSize = length;
			entry.StoredCompression = Compression::Stored;
			entry.Type = ClassifyPakAsset(entry.Path);
			archive->_entries.push_back(std::move(entry));
		}
	}
	else if (header.size() >= ExtendedHeaderSize && ReadU32(header.data()) == ExtendedMagic)
	{
		if (archive->_fileSize < ExtendedHeaderSize)
		{
			throw AssetException{fmt::format("PXPK header is truncated in '{}'", archivePath)};
		}

		const std::uint16_t version = ReadU16(header.data() + 4);
		const std::uint16_t headerSize = ReadU16(header.data() + 6);
		const std::uint32_t flags = ReadU32(header.data() + 8);
		entryCount = ReadU32(header.data() + 12);
		const std::uint64_t directoryOffset = ReadU64(header.data() + 16);
		const std::uint64_t directoryLength = ReadU64(header.data() + 24);
		const std::uint32_t directoryCrc = ReadU32(header.data() + 32);

		if (version != ExtendedVersion || headerSize != ExtendedHeaderSizeField)
		{
			throw AssetException{fmt::format("Unsupported PXPK version {} in '{}'", version, archivePath)};
		}

		if (flags != 0 || ReadU32(header.data() + 36) != 0
			|| ReadU64(header.data() + 40) != 0 || ReadU64(header.data() + 48) != 0 || ReadU64(header.data() + 56) != 0)
		{
			throw AssetException{fmt::format("Unsupported PXPK reserved/flag fields in '{}'", archivePath)};
		}

		if (directoryOffset < ExtendedHeaderSize || !HasRange(directoryOffset, directoryLength, archive->_fileSize)
			|| directoryLength > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
		{
			throw AssetException{fmt::format("PXPK directory range is invalid in '{}'", archivePath)};
		}

		if (entryCount > 0 && static_cast<std::uint64_t>(entryCount) * (ExtendedEntryHeaderSize + 1) > directoryLength)
		{
			throw AssetException{fmt::format("PXPK entry count cannot fit into directory in '{}'", archivePath)};
		}

		archive->_format = PakFormat::PrimeXtPak;
		directory.resize(static_cast<std::size_t>(directoryLength));

		if (directoryLength > 0)
		{
			if (!SeekAbsolute(archive->_file.get(), directoryOffset)
				|| std::fread(directory.data(), 1, directory.size(), archive->_file.get()) != directory.size())
			{
				throw AssetException{fmt::format("Unable to read PXPK directory in '{}'", archivePath)};
			}
		}

		if (ComputeCrc32(directory) != directoryCrc)
		{
			throw AssetException{fmt::format("PXPK directory CRC32 mismatch in '{}'", archivePath)};
		}

		std::size_t cursor = 0;
		archive->_entries.reserve(entryCount);

		for (std::uint32_t i = 0; i < entryCount; ++i)
		{
			if (!HasRange(cursor, ExtendedEntryHeaderSize, directory.size()))
			{
				throw AssetException{fmt::format("PXPK entry {} header is truncated in '{}'", i, archivePath)};
			}

			const std::byte* entryHeader = directory.data() + cursor;
			const std::uint32_t entryFlags = ReadU32(entryHeader + 0);
			const std::uint32_t method = ReadU32(entryHeader + 4);
			const std::uint32_t assetTypeValue = ReadU32(entryHeader + 8);
			const std::uint32_t crc = ReadU32(entryHeader + 12);
			const std::uint64_t dataOffset = ReadU64(entryHeader + 16);
			const std::uint64_t storedSize = ReadU64(entryHeader + 24);
			const std::uint64_t uncompressedSize = ReadU64(entryHeader + 32);
			const std::uint32_t nameLength = ReadU32(entryHeader + 40);
			const std::uint32_t reserved = ReadU32(entryHeader + 44);
			cursor += ExtendedEntryHeaderSize;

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
				throw AssetException{fmt::format("PXPK entry {} has unknown compression {} in '{}'", i, method, archivePath)};
			}

			AssetType type;
			if (!AssetTypeFromUInt(assetTypeValue, type))
			{
				throw AssetException{fmt::format("PXPK entry {} has invalid asset type {} in '{}'", i, assetTypeValue, archivePath)};
			}

			if (entryFlags != 0 || reserved != 0 || nameLength == 0 || nameLength > ExtendedMaxPathLength
				|| !HasRange(cursor, nameLength, directory.size()))
			{
				throw AssetException{fmt::format("PXPK entry {} has invalid path/reserved fields in '{}'", i, archivePath)};
			}

			const auto* nameBytes = reinterpret_cast<const char*>(directory.data() + cursor);
			if (std::memchr(nameBytes, 0, nameLength) != nullptr)
			{
				throw AssetException{fmt::format("PXPK entry {} path contains NUL in '{}'", i, archivePath)};
			}

			std::string originalName{nameBytes, nameLength};
			cursor += nameLength;

			if (!HasRange(dataOffset, storedSize, archive->_fileSize) || dataOffset < ExtendedHeaderSize)
			{
				throw AssetException{fmt::format("PXPK entry '{}' data range is invalid in '{}'", originalName, archivePath)};
			}

			if (compression == Compression::Stored && storedSize != uncompressedSize)
			{
				throw AssetException{fmt::format("PXPK stored entry '{}' has mismatched sizes in '{}'", originalName, archivePath)};
			}

			constexpr std::uint64_t maxEntrySize = 1ULL << 30;
			if (uncompressedSize > maxEntrySize || storedSize > maxEntrySize)
			{
				throw AssetException{fmt::format("PXPK entry '{}' is too large to mount", originalName)};
			}

			MountedEntry entry;
			entry.OriginalPath = std::move(originalName);
			entry.Path = NormalizePakPathForDisplay(entry.OriginalPath);
			entry.Offset = dataOffset;
			entry.StoredSize = storedSize;
			entry.UncompressedSize = uncompressedSize;
			entry.StoredCompression = compression;
			entry.Crc32 = crc;
			entry.Type = type;
			archive->_entries.push_back(std::move(entry));
		}

		if (cursor != directory.size())
		{
			throw AssetException{fmt::format("PXPK directory has trailing data in '{}'", archivePath)};
		}
	}
	else
	{
		throw AssetException{fmt::format("'{}' is not a supported PACK or PXPK package", archivePath)};
	}

	// Build the lookup table. The first entry in archive order wins for
	// duplicates; Edit/Extract operates on all entries.
	for (std::size_t i = 0; i < archive->_entries.size(); ++i)
	{
		const auto& entry = archive->_entries[i];
		if (entry.StoredCompression != Compression::Zlib && entry.StoredCompression != Compression::Stored)
		{
			continue;
		}

		std::string reason;
		if (!IsSafeRelativePakPath(entry.Path, &reason))
		{
			continue;
		}

		const std::string key = LowerAscii(NormalizeLookupPath(entry.Path));
		if (!key.empty())
		{
			archive->_lookup.emplace(std::move(key), i);
		}
	}

	return archive;
}

std::optional<std::size_t> MountedArchive::FindEntry(std::string_view internalPath) const
{
	const std::string key = LowerAscii(NormalizeLookupPath(internalPath));
	if (key.empty())
	{
		return std::nullopt;
	}

	const auto it = _lookup.find(key);
	if (it == _lookup.end())
	{
		return std::nullopt;
	}

	return it->second;
}

std::vector<std::byte> MountedArchive::ReadRange(std::uint64_t offset, std::uint64_t length) const
{
	if (length > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
	{
		throw AssetException{"Mounted package entry is too large"};
	}

	std::vector<std::byte> result(static_cast<std::size_t>(length));
	if (length == 0)
	{
		return result;
	}

	if (!SeekAbsolute(_file.get(), offset))
	{
		throw AssetException{"Unable to seek to package entry"};
	}

	if (std::fread(result.data(), 1, result.size(), _file.get()) != result.size())
	{
		throw AssetException{"Unable to read package entry"};
	}

	return result;
}

std::vector<std::byte> MountedArchive::ReadEntry(std::size_t index) const
{
	if (index >= _entries.size())
	{
		throw AssetException{"Package entry index is out of range"};
	}

	const auto& entry = _entries[index];
	const std::uint64_t storedSize = entry.StoredSize;
	const std::uint64_t uncompressedSize = entry.UncompressedSize;

	if (entry.StoredCompression == Compression::Stored && storedSize != uncompressedSize)
	{
		throw AssetException{fmt::format("Stored package entry '{}' has mismatched sizes", entry.OriginalPath)};
	}

	std::lock_guard<std::mutex> lock{_mutex};
	const auto stored = ReadRange(entry.Offset, storedSize);

	std::vector<std::byte> data;
	if (entry.StoredCompression == Compression::Stored)
	{
		data = stored;
	}
	else if (entry.StoredCompression == Compression::Zlib)
	{
		std::string error;
		if (!DecompressZlib(stored, static_cast<std::size_t>(uncompressedSize), data, &error))
		{
			throw AssetException{fmt::format("Unable to decompress package entry '{}': {}", entry.OriginalPath, error)};
		}
	}
	else
	{
		throw AssetException{fmt::format("Package entry '{}' uses an unsupported compression method", entry.OriginalPath)};
	}

	if (_format == PakFormat::PrimeXtPak && ComputeCrc32(data) != entry.Crc32)
	{
		throw AssetException{fmt::format("Package entry '{}' CRC32 mismatch", entry.OriginalPath)};
	}

	return data;
}
}
