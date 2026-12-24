#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include <miniz.h>

#include "formats/pak/Lz4Container.hpp"
#include "formats/pak/PakArchive.hpp"

namespace pak
{
namespace
{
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

bool EndsWithIgnoreCase(std::string_view value, std::string_view suffix)
{
	if (value.size() < suffix.size())
	{
		return false;
	}

	const std::string_view tail = value.substr(value.size() - suffix.size());
	return LowerAscii(tail) == LowerAscii(suffix);
}

std::string ExtensionLower(std::string_view path)
{
	const auto slash = path.find_last_of("/\\");
	const auto dot = path.find_last_of('.');
	if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash))
	{
		return {};
	}

	return LowerAscii(path.substr(dot + 1));
}

std::string BaseNameLower(std::string_view path)
{
	const auto slash = path.find_last_of("/\\");
	const auto start = slash == std::string_view::npos ? 0 : slash + 1;
	return LowerAscii(path.substr(start));
}
}

const char* ToString(PakFormat format)
{
	switch (format)
	{
	case PakFormat::QuakePak: return "Quake PACK";
	case PakFormat::PrimeXtPak: return "PrimeXT PXPK";
	}

	return "Unknown";
}

const char* ToString(Compression compression)
{
	switch (compression)
	{
	case Compression::Stored: return "Stored";
	case Compression::Zlib: return "Zlib";
	case Compression::Lz4: return "LZ4";
	}

	return "Unknown";
}

const char* ToString(AssetType type)
{
	switch (type)
	{
	case AssetType::Unknown: return "Unknown";
	case AssetType::Text: return "Text";
	case AssetType::Shader: return "Shader";
	case AssetType::NormalMap: return "Normal map";
	case AssetType::Texture: return "Texture";
	case AssetType::StudioModel: return "Studio model";
	case AssetType::Sprite: return "Sprite";
	case AssetType::Map: return "Map";
	case AssetType::Sound: return "Sound";
	case AssetType::Script: return "Script";
	case AssetType::Binary: return "Binary";
	}

	return "Unknown";
}

bool AssetTypeFromUInt(std::uint32_t value, AssetType& result)
{
	if (value > static_cast<std::uint32_t>(AssetType::Binary))
	{
		return false;
	}

	result = static_cast<AssetType>(value);
	return true;
}

std::string NormalizePakPathForDisplay(std::string_view storedPath)
{
	std::string result{storedPath};

	for (char& ch : result)
	{
		if (ch == '\\')
		{
			ch = '/';
		}
	}

	while (result.rfind("./", 0) == 0)
	{
		result.erase(0, 2);
	}

	return result;
}

std::string NormalizePakPathForStorage(std::string_view path)
{
	std::string result = NormalizePakPathForDisplay(path);

	while (!result.empty() && result.back() == '/')
	{
		result.pop_back();
	}

	return result;
}

bool IsSafeRelativePakPath(std::string_view path, std::string* reason)
{
	auto fail = [&](std::string message)
	{
		if (reason)
		{
			*reason = std::move(message);
		}
		return false;
	};

	if (path.empty())
	{
		return fail("Path is empty");
	}

	if (path.find('\0') != std::string_view::npos)
	{
		return fail("Path contains a NUL byte");
	}

	if (path.front() == '/' || path.front() == '\\')
	{
		return fail("Path is absolute");
	}

	if (path.back() == '/' || path.back() == '\\')
	{
		return fail("Path ends with a directory separator");
	}

	const std::string display = NormalizePakPathForDisplay(path);
	if (display.size() >= 2 && std::isalpha(static_cast<unsigned char>(display[0])) && display[1] == ':')
	{
		return fail("Path contains a drive prefix");
	}

	std::size_t start = 0;
	while (start <= display.size())
	{
		const auto slash = display.find('/', start);
		const std::string_view component = slash == std::string::npos
			? std::string_view{display}.substr(start)
			: std::string_view{display}.substr(start, slash - start);

		if (component.empty())
		{
			return fail("Path contains an empty directory component");
		}

		if (component == "." || component == "..")
		{
			return fail("Path contains a '.' or '..' component");
		}

		if (component.find(':') != std::string_view::npos)
		{
			return fail("Path component contains a colon");
		}

		for (const unsigned char ch : component)
		{
			if (ch < 32 || ch == 127)
			{
				return fail("Path contains a control character");
			}
		}

		if (slash == std::string::npos)
		{
			break;
		}

		start = slash + 1;
	}

	return true;
}

bool SafePakPathToFilesystemPath(std::string_view path, std::string& result, std::string* reason)
{
	if (!IsSafeRelativePakPath(path, reason))
	{
		return false;
	}

	result = NormalizePakPathForDisplay(path);
	return true;
}

AssetType ClassifyPakAsset(std::string_view path)
{
	const std::string normalized = NormalizePakPathForDisplay(path);
	const std::string extension = ExtensionLower(normalized);
	const std::string base = BaseNameLower(normalized);

	if (extension == "glsl" || extension == "vert" || extension == "frag" || extension == "geom"
		|| extension == "comp" || extension == "hlsl" || extension == "shader"
		|| normalized.rfind("glsl/", 0) == 0 || normalized.find("/glsl/") != std::string::npos)
	{
		return AssetType::Shader;
	}

	if ((base.find("_norm") != std::string::npos || base.find("_normal") != std::string::npos
		|| base.find(".norm") != std::string::npos)
		&& IsImagePath(normalized))
	{
		return AssetType::NormalMap;
	}

	if (IsImagePath(normalized))
	{
		return AssetType::Texture;
	}

	if (extension == "mdl")
	{
		return AssetType::StudioModel;
	}

	if (extension == "spr")
	{
		return AssetType::Sprite;
	}

	if (extension == "bsp" || extension == "map")
	{
		return AssetType::Map;
	}

	if (extension == "wav" || extension == "mp3" || extension == "ogg" || extension == "opus")
	{
		return AssetType::Sound;
	}

	if (extension == "mat" || extension == "def" || extension == "cfg" || extension == "rc"
		|| extension == "aur" || extension == "json" || extension == "lst" || extension == "liblist.gam"
		|| extension == "gameinfo")
	{
		return AssetType::Script;
	}

	if (IsTextPreviewPath(normalized))
	{
		return AssetType::Text;
	}

	if (!extension.empty())
	{
		return AssetType::Binary;
	}

	return AssetType::Unknown;
}

std::uint32_t ComputeCrc32(const void* data, std::size_t size)
{
	return static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT,
		static_cast<const unsigned char*>(data), size));
}

std::uint32_t ComputeCrc32(const std::vector<std::byte>& data)
{
	return ComputeCrc32(data.data(), data.size());
}

bool CompressZlib(const std::vector<std::byte>& input, int level,
	std::vector<std::byte>& output, std::string* error)
{
	const int clampedLevel = std::clamp(level, 0, 9);
	mz_ulong destinationLength = mz_compressBound(static_cast<mz_ulong>(input.size()));
	output.resize(static_cast<std::size_t>(destinationLength));

	const int result = mz_compress2(
		reinterpret_cast<unsigned char*>(output.data()), &destinationLength,
		reinterpret_cast<const unsigned char*>(input.data()),
		static_cast<mz_ulong>(input.size()), clampedLevel);

	if (result != MZ_OK)
	{
		output.clear();
		if (error)
		{
			*error = "Zlib compression failed";
		}
		return false;
	}

	output.resize(static_cast<std::size_t>(destinationLength));
	return true;
}

bool DecompressZlib(const std::vector<std::byte>& input, std::size_t expectedSize,
	std::vector<std::byte>& output, std::string* error)
{
	output.resize(expectedSize);
	mz_ulong destinationLength = static_cast<mz_ulong>(expectedSize);

	const int result = mz_uncompress(
		reinterpret_cast<unsigned char*>(output.data()), &destinationLength,
		reinterpret_cast<const unsigned char*>(input.data()),
		static_cast<mz_ulong>(input.size()));

	if (result != MZ_OK || static_cast<std::size_t>(destinationLength) != expectedSize)
	{
		output.clear();
		if (error)
		{
			*error = "Zlib decompression failed or produced an unexpected size";
		}
		return false;
	}

	return true;
}

bool IsKnownCompression(std::uint32_t method)
{
	return method <= static_cast<std::uint32_t>(Compression::Lz4);
}

bool DecompressEntry(Compression method, std::vector<std::byte>&& stored, std::size_t expectedSize,
	std::vector<std::byte>& output, std::string* error)
{
	switch (method)
	{
	case Compression::Stored:
		output = std::move(stored);
		break;

	case Compression::Zlib:
		return DecompressZlib(stored, expectedSize, output, error);

	case Compression::Lz4:
		if (!DecompressLz4(stored, output, error))
		{
			return false;
		}
		break;
	}

	if (output.size() != expectedSize)
	{
		output.clear();
		if (error)
		{
			*error = "The unpacked size does not match the directory";
		}
		return false;
	}

	return true;
}

bool IsImagePath(std::string_view path)
{
	const std::string extension = ExtensionLower(path);
	return extension == "png" || extension == "bmp" || extension == "tga" || extension == "jpg"
		|| extension == "jpeg" || extension == "dds" || extension == "gif" || extension == "webp";
}

bool IsTextPreviewPath(std::string_view path)
{
	const std::string extension = ExtensionLower(path);
	return extension == "txt" || extension == "cfg" || extension == "rc" || extension == "json"
		|| extension == "md" || extension == "xml" || extension == "ini" || extension == "log"
		|| extension == "def" || extension == "mat" || extension == "glsl" || extension == "vert"
		|| extension == "frag" || extension == "fs" || extension == "vs" || extension == "h"
		|| extension == "inc" || extension == "lst" || extension == "gam";
}

std::size_t CountDuplicateEntries(const PakArchive& archive, std::size_t index)
{
	if (index >= archive.Entries.size())
	{
		return 0;
	}

	const std::string target = LowerAscii(NormalizePakPathForDisplay(archive.Entries[index].Path));
	std::size_t count = 0;

	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		if (i == index)
		{
			continue;
		}

		if (LowerAscii(NormalizePakPathForDisplay(archive.Entries[i].Path)) == target)
		{
			++count;
		}
	}

	return count;
}
}
