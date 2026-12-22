#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/pak/PakArchive.hpp"

namespace pak
{
struct MountedEntry
{
	std::string Path; // normalized display path
	std::string OriginalPath;
	std::uint64_t Offset = 0;
	std::uint64_t StoredSize = 0;
	std::uint64_t UncompressedSize = 0;
	Compression StoredCompression = Compression::Stored;
	std::uint32_t Crc32 = 0;
	AssetType Type = AssetType::Unknown;
};

/**
*	@brief Lazy read-only mounted PAK/PXPK archive.
*
*	Only the header and directory are read on open. Entry payloads are read
*	(and decompressed if needed) on demand, so mounting never extracts the whole
*	archive into memory or to disk. The mounted view is always read-only;
*	changes are made through PakEditWidget and explicitly saved.
*/
class MountedArchive final : public std::enable_shared_from_this<MountedArchive>
{
public:
	static std::shared_ptr<MountedArchive> Open(const std::filesystem::path& archivePath);

	MountedArchive(const MountedArchive&) = delete;
	MountedArchive& operator=(const MountedArchive&) = delete;

	const std::filesystem::path& GetArchivePath() const { return _archivePath; }
	PakFormat GetFormat() const { return _format; }
	const std::vector<MountedEntry>& GetEntries() const { return _entries; }

	std::optional<std::size_t> FindEntry(std::string_view internalPath) const;

	/**
	*	@brief Reads one entry lazily, verifying size and CRC32 where applicable.
	*/
	std::vector<std::byte> ReadEntry(std::size_t index) const;

	std::uint64_t GetFileSize() const { return _fileSize; }
	std::uint64_t GetCacheStamp() const { return _cacheStamp; }

private:
	MountedArchive() = default;

	static std::uint64_t GetFileLength(std::FILE* file, const std::filesystem::path& fileName);
	std::vector<std::byte> ReadRange(std::uint64_t offset, std::uint64_t length) const;

	std::filesystem::path _archivePath;
	std::shared_ptr<std::FILE> _file;
	PakFormat _format = PakFormat::QuakePak;
	std::uint64_t _fileSize = 0;
	std::uint64_t _cacheStamp = 0;
	std::vector<MountedEntry> _entries;
	std::unordered_map<std::string, std::size_t> _lookup;
	mutable std::mutex _mutex;
};
}
