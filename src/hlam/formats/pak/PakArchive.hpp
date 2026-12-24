#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pak
{
inline constexpr std::size_t StandardHeaderSize = 12;
inline constexpr std::size_t StandardEntrySize = 64;
inline constexpr std::size_t StandardNameFieldLength = 56;
inline constexpr std::size_t StandardMaxPathLength = StandardNameFieldLength - 1;

inline constexpr std::size_t ExtendedHeaderSize = 64;
inline constexpr std::size_t ExtendedEntryHeaderSize = 48;
inline constexpr std::size_t ExtendedMaxPathLength = 4096;
inline constexpr std::uint16_t ExtendedVersion = 1;
inline constexpr std::uint16_t ExtendedHeaderSizeField = 64;

enum class PakFormat : std::uint32_t
{
	QuakePak = 0,
	PrimeXtPak = 1
};

enum class Compression : std::uint32_t
{
	Stored = 0,
	Zlib = 1,
	Lz4 = 2
};

enum class AssetType : std::uint32_t
{
	Unknown = 0,
	Text = 1,
	Shader = 2,
	NormalMap = 3,
	Texture = 4,
	StudioModel = 5,
	Sprite = 6,
	Map = 7,
	Sound = 8,
	Script = 9,
	Binary = 10
};

struct PakEntry
{
	std::string Path; // original stored path bytes
	std::uint64_t OriginalOffset = 0;
	std::uint64_t OriginalStoredSize = 0;
	std::uint64_t OriginalUncompressedSize = 0;
	Compression OriginalCompression = Compression::Stored;
	std::uint32_t Crc32 = 0;
	AssetType Type = AssetType::Unknown;
	std::vector<std::byte> Data; // uncompressed contents

	bool IsEmpty() const { return Data.empty(); }
};

struct PakArchive
{
	PakFormat Format = PakFormat::QuakePak;
	std::vector<PakEntry> Entries;
	std::vector<std::byte> TrailingData;
};

struct PakSaveOptions
{
	bool CompressEntries = true;
	Compression Method = Compression::Zlib; // for entries that shrink
	int CompressionLevel = 6;
};

const char* ToString(PakFormat format);
const char* ToString(Compression compression);
const char* ToString(AssetType type);

bool AssetTypeFromUInt(std::uint32_t value, AssetType& result);

/**
*	@brief Replaces backslashes with slashes and removes a leading "./" for UI display.
*
*	The original stored path is never modified by this helper.
*/
std::string NormalizePakPathForDisplay(std::string_view storedPath);

/**
*	@brief Normalizes a newly imported/edited archive path (slashes, no leading "./").
*/
std::string NormalizePakPathForStorage(std::string_view path);

/**
*	@brief Checks that a stored path is safe to extract below a chosen directory.
*/
bool IsSafeRelativePakPath(std::string_view path, std::string* reason = nullptr);

/**
*	@brief Converts a safe archive path into a relative filesystem path.
*/
bool SafePakPathToFilesystemPath(std::string_view path, std::string& result, std::string* reason = nullptr);

AssetType ClassifyPakAsset(std::string_view path);

std::uint32_t ComputeCrc32(const void* data, std::size_t size);
std::uint32_t ComputeCrc32(const std::vector<std::byte>& data);

bool CompressZlib(const std::vector<std::byte>& input, int level,
	std::vector<std::byte>& output, std::string* error = nullptr);
bool DecompressZlib(const std::vector<std::byte>& input, std::size_t expectedSize,
	std::vector<std::byte>& output, std::string* error = nullptr);

/**
*	@brief Unpacks the stored bytes of an entry and checks the expected size.
*/
bool DecompressEntry(Compression method, std::vector<std::byte>&& stored, std::size_t expectedSize,
	std::vector<std::byte>& output, std::string* error = nullptr);

bool IsKnownCompression(std::uint32_t method);

bool IsImagePath(std::string_view path);
bool IsTextPreviewPath(std::string_view path);

/**
*	@brief Returns how many other entries share the same path (case-insensitive).
*/
std::size_t CountDuplicateEntries(const PakArchive& archive, std::size_t index);
}
