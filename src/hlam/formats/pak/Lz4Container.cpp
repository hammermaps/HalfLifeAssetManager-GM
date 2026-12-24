#include <algorithm>
#include <cstdint>
#include <cstring>

#include <lz4.h>
#include <lz4hc.h>
#include <miniz.h>

#include "formats/pak/Lz4Container.hpp"

namespace pak
{
namespace
{
constexpr char Magic[] = {'P', 'X', 'L', 'Z'};
constexpr std::uint32_t VersionAndHeaderSize = 1u | (32u << 16);
constexpr std::size_t HeaderSize = 32;
constexpr std::size_t BlockSize = 256 * 1024;
constexpr std::size_t MinBlockSize = 4 * 1024;
constexpr std::size_t MaxBlockSize = 16 * 1024 * 1024;
constexpr std::size_t MaxFileSize = 0x7FFFFFFF;

std::uint32_t Read32(const std::byte* data)
{
	std::uint32_t value = 0;
	for (int i = 0; i < 4; ++i)
	{
		value |= std::to_integer<std::uint32_t>(data[i]) << (8 * i);
	}
	return value;
}

void Write32(std::byte* data, std::uint32_t value)
{
	for (int i = 0; i < 4; ++i)
	{
		data[i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
	}
}

std::uint32_t Crc32(const std::byte* data, std::size_t size)
{
	return static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(data), size));
}

bool Fail(std::vector<std::byte>& output, std::string* error, const char* message)
{
	output.clear();
	if (error)
	{
		*error = message;
	}
	return false;
}
}

bool IsLz4Container(const void* data, std::size_t size)
{
	return size >= sizeof(Magic) && std::memcmp(data, Magic, sizeof(Magic)) == 0;
}

bool CompressLz4(const std::vector<std::byte>& input, std::vector<std::byte>& output, std::string* error)
{
	if (input.size() > MaxFileSize)
	{
		return Fail(output, error, "LZ4 entries over 2 GB are not supported");
	}

	const std::size_t blockCount = (input.size() + BlockSize - 1) / BlockSize;
	std::vector<char> packed(static_cast<std::size_t>(LZ4_compressBound(static_cast<int>(BlockSize))));

	output.assign(HeaderSize + blockCount * 4, std::byte{0});

	for (std::size_t i = 0; i < blockCount; ++i)
	{
		const std::byte* block = input.data() + i * BlockSize;
		const int length = static_cast<int>(std::min(BlockSize, input.size() - i * BlockSize));
		const int size = LZ4_compress_HC(reinterpret_cast<const char*>(block), packed.data(), length,
			static_cast<int>(packed.size()), LZ4HC_CLEVEL_MAX);

		// A block that does not shrink is stored unchanged
		const bool stored = size <= 0 || size >= length;
		const auto* source = stored ? block : reinterpret_cast<const std::byte*>(packed.data());
		const int sourceSize = stored ? length : size;

		Write32(output.data() + HeaderSize + i * 4, static_cast<std::uint32_t>(sourceSize));
		output.insert(output.end(), source, source + sourceSize);
	}

	std::memcpy(output.data(), Magic, sizeof(Magic));
	Write32(output.data() + 4, VersionAndHeaderSize);
	Write32(output.data() + 8, static_cast<std::uint32_t>(BlockSize));
	Write32(output.data() + 12, static_cast<std::uint32_t>(blockCount));
	Write32(output.data() + 16, static_cast<std::uint32_t>(input.size()));
	Write32(output.data() + 24, Crc32(input.data(), input.size()));
	Write32(output.data() + 28, Crc32(output.data() + HeaderSize, blockCount * 4));
	return true;
}

bool DecompressLz4(const std::vector<std::byte>& input, std::vector<std::byte>& output, std::string* error)
{
	if (input.size() < HeaderSize || !IsLz4Container(input.data(), input.size())
		|| Read32(input.data() + 4) != VersionAndHeaderSize)
	{
		return Fail(output, error, "Unsupported LZ4 container");
	}

	const std::size_t blockSize = Read32(input.data() + 8);
	const std::size_t blockCount = Read32(input.data() + 12);
	const std::size_t size = Read32(input.data() + 16);

	if (blockSize < MinBlockSize || blockSize > MaxBlockSize || size > MaxFileSize || Read32(input.data() + 20) != 0
		|| blockCount != (size + blockSize - 1) / blockSize || blockCount > (input.size() - HeaderSize) / 4)
	{
		return Fail(output, error, "Damaged LZ4 container header");
	}

	const std::byte* table = input.data() + HeaderSize;

	if (Crc32(table, blockCount * 4) != Read32(input.data() + 28))
	{
		return Fail(output, error, "Damaged LZ4 block table");
	}

	std::size_t position = HeaderSize + blockCount * 4;
	output.resize(size);

	for (std::size_t i = 0; i < blockCount; ++i)
	{
		const std::size_t stored = Read32(table + i * 4);
		const std::size_t length = std::min(blockSize, size - i * blockSize);
		std::byte* block = output.data() + i * blockSize;

		if (stored == 0 || stored > length || stored > input.size() - position)
		{
			return Fail(output, error, "Damaged LZ4 block table");
		}

		if (stored == length)
		{
			std::memcpy(block, input.data() + position, length);
		}
		else if (LZ4_decompress_safe(reinterpret_cast<const char*>(input.data() + position),
			reinterpret_cast<char*>(block), static_cast<int>(stored), static_cast<int>(length)) != static_cast<int>(length))
		{
			return Fail(output, error, "Damaged LZ4 block");
		}

		position += stored;
	}

	if (position != input.size() || Crc32(output.data(), output.size()) != Read32(input.data() + 24))
	{
		return Fail(output, error, "LZ4 data does not match its checksum");
	}

	return true;
}
}
