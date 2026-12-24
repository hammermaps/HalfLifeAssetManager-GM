// Standalone PAK/PXPK format regression test.
// Build (from utils/hlam, after configuring the HLAM build):
// g++ -std=c++20 -O0 -g -fPIC -DFMT_HEADER_ONLY -DMINIZ_STATIC_DEFINE -Isrc/hlam \
//   -I../../build/hlam -I../../build/hlam/vcpkg_installed/x64-linux/include \
//   -I../../build/hlam/vcpkg_installed/x64-linux/include/miniz \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5 \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtGui \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtCore \
//   tests/pak_test.cpp src/hlam/formats/pak/PakArchive.cpp src/hlam/formats/pak/PakIO.cpp \
//   src/hlam/formats/pak/Lz4Container.cpp src/hlam/formats/pak/PakMount.cpp src/hlam/utility/IOUtils.cpp \
//   ../../build/hlam/vcpkg_installed/x64-linux/lib/libminiz.a ../../build/hlam/vcpkg_installed/x64-linux/lib/liblz4.a \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Core.so.5 \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Gui.so.5 \
//   -Wl,-rpath,$HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu -o pak_test && ./pak_test

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "application/AssetIO.hpp"
#include "formats/pak/Lz4Container.hpp"
#include "formats/pak/PakArchive.hpp"
#include "formats/pak/PakIO.hpp"
#include "formats/pak/PakMount.hpp"

using namespace pak;

namespace
{
const std::filesystem::path TestDirectory = std::filesystem::temp_directory_path() / "hlam_pak_test";

std::vector<std::byte> Bytes(std::string_view text)
{
	std::vector<std::byte> result(text.size());
	std::memcpy(result.data(), text.data(), text.size());
	return result;
}

std::vector<std::byte> Bytes(std::initializer_list<int> values)
{
	std::vector<std::byte> result;
	for (int value : values)
	{
		result.push_back(static_cast<std::byte>(value));
	}
	return result;
}

void WriteFile(const std::filesystem::path& path, const std::vector<std::byte>& data)
{
	std::ofstream out{path, std::ios::binary | std::ios::trunc};
	out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<std::byte> ReadFile(const std::filesystem::path& path)
{
	std::ifstream in{path, std::ios::binary};
	std::vector<char> raw((std::istreambuf_iterator<char>(in)), {});
	std::vector<std::byte> result(raw.size());
	if (!raw.empty())
	{
		std::memcpy(result.data(), raw.data(), raw.size());
	}
	return result;
}

PakArchive LoadFile(const std::filesystem::path& path)
{
	FILE* file = std::fopen(path.string().c_str(), "rb");
	assert(file);
	try
	{
		auto archive = LoadPakArchive(path, file);
		std::fclose(file);
		return archive;
	}
	catch (...)
	{
		std::fclose(file);
		throw;
	}
}

void ExpectPakThrow(const std::vector<std::byte>& bytes, const char* label)
{
	const auto path = TestDirectory / "bad.pak";
	WriteFile(path, bytes);
	FILE* file = std::fopen(path.string().c_str(), "rb");
	assert(file);
	bool threw = false;
	try
	{
		LoadPakArchive(path, file);
	}
	catch (const AssetException&)
	{
		threw = true;
	}
	std::fclose(file);
	if (!threw)
	{
		std::cerr << "Expected PAK exception for: " << label << "\n";
	}
	assert(threw && label);
}

std::uint32_t ReadU32(const std::vector<std::byte>& bytes, std::size_t offset)
{
	const auto* p = reinterpret_cast<const std::uint8_t*>(bytes.data() + offset);
	return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8)
		| (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t ReadU64(const std::vector<std::byte>& bytes, std::size_t offset)
{
	return static_cast<std::uint64_t>(ReadU32(bytes, offset))
		| (static_cast<std::uint64_t>(ReadU32(bytes, offset + 4)) << 32);
}

void TestPathSafetyAndClassification()
{
	std::string reason;
	assert(IsSafeRelativePakPath("glsl/hdr_probes.h", &reason));
	assert(IsSafeRelativePakPath("textures/wall_norm.tga", &reason));
	assert(IsSafeRelativePakPath("a..b/file.txt", &reason));
	assert(!IsSafeRelativePakPath("", &reason));
	assert(!IsSafeRelativePakPath("/etc/passwd", &reason));
	assert(!IsSafeRelativePakPath("../outside.txt", &reason));
	assert(!IsSafeRelativePakPath("folder/../outside.txt", &reason));
	assert(!IsSafeRelativePakPath("folder\\..\\outside.txt", &reason));
	assert(!IsSafeRelativePakPath("C:/windows/file.txt", &reason));
	assert(!IsSafeRelativePakPath("folder//file.txt", &reason));
	assert(!IsSafeRelativePakPath("folder/", &reason));
	assert(!IsSafeRelativePakPath(std::string_view{"bad\0name", 8}, &reason));

	assert(NormalizePakPathForDisplay("./textures\\wall_norm.tga") == "textures/wall_norm.tga");
	assert(NormalizePakPathForStorage("./textures\\wall_norm.tga") == "textures/wall_norm.tga");

	assert(ClassifyPakAsset("glsl/hdr_probes.h") == AssetType::Shader);
	assert(ClassifyPakAsset("shaders/test.frag") == AssetType::Shader);
	assert(ClassifyPakAsset("textures/brick_wall_norm.tga") == AssetType::NormalMap);
	assert(ClassifyPakAsset("textures/brick_wall_normal.dds") == AssetType::NormalMap);
	assert(ClassifyPakAsset("textures/brick_wall.tga") == AssetType::Texture);
	assert(ClassifyPakAsset("models/props/test.mdl") == AssetType::StudioModel);
	assert(ClassifyPakAsset("sprites/glow.spr") == AssetType::Sprite);
	assert(ClassifyPakAsset("maps/test.bsp") == AssetType::Map);
	assert(ClassifyPakAsset("sound/test.wav") == AssetType::Sound);
	assert(ClassifyPakAsset("scripts/materials.def") == AssetType::Script);
	assert(ClassifyPakAsset("readme.txt") == AssetType::Text);
	assert(ClassifyPakAsset("data/blob.bin") == AssetType::Binary);

	std::vector<std::byte> compressed;
	assert(CompressZlib(Bytes("hello hello hello hello hello"), 6, compressed));
	assert(!compressed.empty());
	std::vector<std::byte> decompressed;
	assert(DecompressZlib(compressed, 29, decompressed));
	assert(decompressed == Bytes("hello hello hello hello hello"));
	assert(ComputeCrc32(Bytes("123456789")) == 0xCBF43926u); // standard CRC-32 check value

	std::cout << "PAK path safety, classification, zlib and CRC: OK\n";
}

void TestStandardPak()
{
	PakArchive archive;
	archive.Format = PakFormat::QuakePak;
	auto add = [&](std::string path, std::vector<std::byte> data)
	{
		PakEntry entry;
		entry.Path = std::move(path);
		entry.Data = std::move(data);
		entry.Crc32 = ComputeCrc32(entry.Data);
		entry.Type = ClassifyPakAsset(entry.Path);
		archive.Entries.push_back(std::move(entry));
	};
	add("glsl/test.glsl", Bytes("void main() { gl_FragColor = vec4(1.0); }\n"));
	add("textures/wall_norm.tga", Bytes({0, 1, 2, 3, 4, 5, 0xFF, 0x00}));
	add("scripts/readme.txt", Bytes("plain text entry"));
	add("maps/test.bsp", Bytes({0x1E, 0, 0, 0}));

	const auto path = TestDirectory / "standard.pak";
	SavePakArchive(path, archive, {});
	const auto bytes = ReadFile(path);
	assert(bytes.size() >= 12);
	assert(std::memcmp(bytes.data(), "PACK", 4) == 0);
	const auto loaded = LoadFile(path);
	assert(loaded.Format == PakFormat::QuakePak);
	assert(loaded.Entries.size() == archive.Entries.size());
	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		assert(loaded.Entries[i].Path == archive.Entries[i].Path);
		assert(loaded.Entries[i].Data == archive.Entries[i].Data);
		assert(loaded.Entries[i].Crc32 == archive.Entries[i].Crc32);
		assert(loaded.Entries[i].Type == archive.Entries[i].Type);
		assert(loaded.Entries[i].OriginalCompression == Compression::Stored);
	}

	// Empty standard archive roundtrip.
	PakArchive empty;
	empty.Format = PakFormat::QuakePak;
	const auto emptyPath = TestDirectory / "empty.pak";
	SavePakArchive(emptyPath, empty);
	const auto emptyLoaded = LoadFile(emptyPath);
	assert(emptyLoaded.Entries.empty());

	// Standard writer rejects paths longer than 55 bytes.
	PakArchive tooLong;
	tooLong.Format = PakFormat::QuakePak;
	PakEntry longEntry;
	longEntry.Path = std::string(56, 'a');
	tooLong.Entries.push_back(longEntry);
	bool threw = false;
	try
	{
		SavePakArchive(TestDirectory / "long.pak", tooLong);
	}
	catch (const AssetException&)
	{
		threw = true;
	}
	assert(threw);

	// Directory stored before data (header 12, directory at 12, data at 76).
	auto manual = Bytes({});
	const std::string name = "dir/file.txt";
	std::vector<std::uint8_t> manualBytes(12 + StandardEntrySize, 0);
	std::memcpy(manualBytes.data(), "PACK", 4);
	const std::uint32_t directoryOffset = 12;
	const std::uint32_t directoryLength = StandardEntrySize;
	const std::uint32_t dataOffset = directoryOffset + directoryLength;
	const std::string payload = "hello";
	std::memcpy(manualBytes.data() + 4, &directoryOffset, 4);
	std::memcpy(manualBytes.data() + 8, &directoryLength, 4);
	std::memcpy(manualBytes.data() + 12, name.data(), name.size());
	std::memcpy(manualBytes.data() + 12 + 56, &dataOffset, 4);
	const std::uint32_t payloadLength = static_cast<std::uint32_t>(payload.size());
	std::memcpy(manualBytes.data() + 12 + 60, &payloadLength, 4);
	manualBytes.insert(manualBytes.end(), payload.begin(), payload.end());
	std::vector<std::byte> manualStd(manualBytes.size());
	std::memcpy(manualStd.data(), manualBytes.data(), manualBytes.size());
	const auto manualPath = TestDirectory / "manual.pak";
	WriteFile(manualPath, manualStd);
	const auto manualLoaded = LoadFile(manualPath);
	assert(manualLoaded.Entries.size() == 1);
	assert(manualLoaded.Entries[0].Path == name);
	assert(manualLoaded.Entries[0].Data == Bytes(payload));

	// Corruptions.
	auto bad = bytes;
	bad[0] = static_cast<std::byte>('X');
	ExpectPakThrow(bad, "bad signature");
	bad = bytes;
	// directory length not multiple of 64
	bad[8] = std::byte{1};
	bad[9] = std::byte{0};
	bad[10] = std::byte{0};
	bad[11] = std::byte{0};
	ExpectPakThrow(bad, "bad directory length");
	bad = bytes;
	// directory offset beyond file
	std::uint32_t huge = 0xFFFFFF00u;
	std::memcpy(bad.data() + 4, &huge, 4);
	ExpectPakThrow(bad, "directory out of range");
	bad = bytes;
	// entry data out of range
	std::uint32_t badOffset = 0xFFFFFF00u;
	std::memcpy(bad.data() + static_cast<std::size_t>(ReadU32(bytes, 4)) + 56, &badOffset, 4);
	ExpectPakThrow(bad, "entry data out of range");
	bad = bytes;
	// truncated file
	bad.resize(bad.size() - 1);
	ExpectPakThrow(bad, "truncated entry data");

	// Unterminated entry name.
	bad = manualStd;
	std::memset(bad.data() + 12, 'X', StandardNameFieldLength);
	ExpectPakThrow(bad, "unterminated name");

	std::cout << "Standard PACK read/write, empty archive and corruption: OK\n";
}

void TestExtendedPxPak()
{
	PakArchive archive;
	archive.Format = PakFormat::PrimeXtPak;

	std::string shader(8000, 'a');
	shader += "\n// encoded shader source\n";
	std::vector<std::byte> normalMap;
	for (int i = 0; i < 4096; ++i)
	{
		normalMap.push_back(static_cast<std::byte>(i & 0xFF));
		normalMap.push_back(static_cast<std::byte>((i * 3) & 0xFF));
		normalMap.push_back(static_cast<std::byte>((i * 7) & 0xFF));
		normalMap.push_back(static_cast<std::byte>(255));
	}

	auto add = [&](std::string path, std::vector<std::byte> data, AssetType type)
	{
		PakEntry entry;
		entry.Path = std::move(path);
		entry.Data = std::move(data);
		entry.Crc32 = ComputeCrc32(entry.Data);
		entry.Type = type;
		archive.Entries.push_back(std::move(entry));
	};
	add("glsl/hdr_probes.h", Bytes(shader), AssetType::Shader);
	add("textures/wall_norm.tga", normalMap, AssetType::NormalMap);
	add("scripts/materials.def", Bytes("material default { diffuseMap wall }\n"), AssetType::Script);
	add("extra/random.bin", Bytes({0x10, 0x20, 0x30, 0x40}), AssetType::Binary);

	const auto path = TestDirectory / "extended.pxpak";
	PakSaveOptions options;
	options.CompressEntries = true;
	SavePakArchive(path, archive, options);
	const auto bytes = ReadFile(path);
	assert(std::memcmp(bytes.data(), "PXPK", 4) == 0);
	assert(static_cast<std::uint16_t>(bytes[4]) == ExtendedVersion);
	assert(static_cast<std::uint16_t>(bytes[6]) == ExtendedHeaderSizeField);
	assert(ReadU32(bytes, 12) == archive.Entries.size());

	// Header and directory CRC must match the stored bytes.
	const std::uint64_t directoryOffset = ReadU64(bytes, 16);
	const std::uint64_t directorySize = ReadU64(bytes, 24);
	assert(directoryOffset >= ExtendedHeaderSize);
	assert(directoryOffset + directorySize == bytes.size());
	std::vector<std::byte> directory(bytes.begin() + static_cast<std::ptrdiff_t>(directoryOffset), bytes.end());
	assert(ComputeCrc32(directory) == ReadU32(bytes, 32));

	// At least the large shader and normal map should be compressed with zlib.
	assert(ReadU32(directory, 4) == static_cast<std::uint32_t>(Compression::Zlib));
	assert(ReadU32(directory, 8) == static_cast<std::uint32_t>(AssetType::Shader));
	assert(ReadU64(directory, 24) < ReadU64(directory, 32));

	const auto loaded = LoadFile(path);
	assert(loaded.Format == PakFormat::PrimeXtPak);
	assert(loaded.Entries.size() == archive.Entries.size());
	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		assert(loaded.Entries[i].Path == archive.Entries[i].Path);
		assert(loaded.Entries[i].Data == archive.Entries[i].Data);
		assert(loaded.Entries[i].Crc32 == archive.Entries[i].Crc32);
		assert(loaded.Entries[i].Type == archive.Entries[i].Type);
	}
	assert(loaded.Entries[0].OriginalCompression == Compression::Zlib);
	assert(loaded.Entries[1].OriginalCompression == Compression::Zlib);

	// LZ4 entries, also through a mounted archive.
	{
		PakSaveOptions lz4Options;
		lz4Options.Method = Compression::Lz4;
		const auto lz4Path = TestDirectory / "lz4.pxpak";
		SavePakArchive(lz4Path, archive, lz4Options);
		const auto lz4Loaded = LoadFile(lz4Path);
		const auto mounted = MountedArchive::Open(lz4Path);
		for (std::size_t i = 0; i < archive.Entries.size(); ++i)
		{
			assert(lz4Loaded.Entries[i].Data == archive.Entries[i].Data);
			const auto index = mounted->FindEntry(archive.Entries[i].Path);
			assert(index && mounted->ReadEntry(*index) == archive.Entries[i].Data);
		}
		assert(lz4Loaded.Entries[0].OriginalCompression == Compression::Lz4);
		assert(lz4Loaded.Entries[0].OriginalStoredSize < lz4Loaded.Entries[0].OriginalUncompressedSize);
		assert(lz4Loaded.Entries[3].OriginalCompression == Compression::Stored);

		std::vector<std::byte> packed, unpacked;
		std::vector<std::byte> large(700000);
		for (std::size_t i = 0; i < large.size(); ++i)
		{
			large[i] = static_cast<std::byte>(i < 300000 ? (i * 2654435761u) >> 24 : i / 999);
		}
		for (const auto& data : {std::vector<std::byte>{}, large})
		{
			assert(CompressLz4(data, packed) && DecompressLz4(packed, unpacked) && unpacked == data);
		}
		for (std::size_t i = 0; i < packed.size(); i += i < 48 ? 1 : 997)
		{
			auto broken = packed;
			broken[i] ^= std::byte{0x5A};
			assert(!DecompressLz4(broken, unpacked) || unpacked == large);
			broken.assign(packed.begin(), packed.begin() + static_cast<std::ptrdiff_t>(i));
			assert(!DecompressLz4(broken, unpacked));
		}
	}

	// Stored mode must not compress but stays byte-identical on load.
	PakSaveOptions storedOptions;
	storedOptions.CompressEntries = false;
	const auto storedPath = TestDirectory / "stored.pxpak";
	SavePakArchive(storedPath, archive, storedOptions);
	const auto storedLoaded = LoadFile(storedPath);
	assert(storedLoaded.Entries.size() == archive.Entries.size());
	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		assert(storedLoaded.Entries[i].Data == archive.Entries[i].Data);
		assert(storedLoaded.Entries[i].OriginalCompression == Compression::Stored);
	}

	// Empty extended archive.
	PakArchive empty;
	empty.Format = PakFormat::PrimeXtPak;
	const auto emptyPath = TestDirectory / "empty.pxpak";
	SavePakArchive(emptyPath, empty);
	const auto emptyLoaded = LoadFile(emptyPath);
	assert(emptyLoaded.Format == PakFormat::PrimeXtPak);
	assert(emptyLoaded.Entries.empty());

	// Extended path support beyond 55 bytes.
	PakArchive longName;
	longName.Format = PakFormat::PrimeXtPak;
	PakEntry longEntry;
	longEntry.Path = "very/long/path/" + std::string(100, 'x') + "/shader.glsl";
	longEntry.Data = Bytes("long path");
	longEntry.Crc32 = ComputeCrc32(longEntry.Data);
	longEntry.Type = ClassifyPakAsset(longEntry.Path);
	longName.Entries.push_back(longEntry);
	const auto longPath = TestDirectory / "long.pxpak";
	SavePakArchive(longPath, longName);
	const auto longLoaded = LoadFile(longPath);
	assert(longLoaded.Entries.size() == 1 && longLoaded.Entries[0].Path == longEntry.Path);

	// Corruptions.
	auto bad = bytes;
	bad[0] = static_cast<std::byte>('X');
	ExpectPakThrow(bad, "PXPK bad signature");
	bad = bytes;
	bad[4] = std::byte{2};
	bad[5] = std::byte{0};
	ExpectPakThrow(bad, "PXPK version");
	bad = bytes;
	bad[8] = std::byte{1};
	ExpectPakThrow(bad, "PXPK flags");
	bad = bytes;
	bad[32] = static_cast<std::byte>(static_cast<unsigned char>(bad[32]) ^ 0xFF);
	ExpectPakThrow(bad, "PXPK directory CRC");
	bad = bytes;
	// corrupt entry compression method in directory (first entry method at +4)
	bad[static_cast<std::size_t>(directoryOffset) + 4] = std::byte{9};
	// fix directory CRC so loader reaches entry validation
	{
		std::vector<std::byte> dirCopy(bad.begin() + static_cast<std::ptrdiff_t>(directoryOffset), bad.end());
		const std::uint32_t crc = ComputeCrc32(dirCopy);
		std::memcpy(bad.data() + 32, &crc, 4);
	}
	ExpectPakThrow(bad, "PXPK unknown compression");
	bad = bytes;
	// corrupt directory size (trailing data)
	{
		std::uint64_t wrong = directorySize - 1;
		std::memcpy(bad.data() + 24, &wrong, 8);
		std::vector<std::byte> dirCopy(bad.begin() + static_cast<std::ptrdiff_t>(directoryOffset),
			bad.begin() + static_cast<std::ptrdiff_t>(directoryOffset + wrong));
		const std::uint32_t crc = ComputeCrc32(dirCopy);
		std::memcpy(bad.data() + 32, &crc, 4);
	}
	ExpectPakThrow(bad, "PXPK truncated directory");
	bad = bytes;
	// corrupt entry CRC in directory
	bad[static_cast<std::size_t>(directoryOffset) + 12] = static_cast<std::byte>(static_cast<unsigned char>(bad[static_cast<std::size_t>(directoryOffset) + 12]) ^ 0xFF);
	{
		std::vector<std::byte> dirCopy(bad.begin() + static_cast<std::ptrdiff_t>(directoryOffset), bad.end());
		const std::uint32_t crc = ComputeCrc32(dirCopy);
		std::memcpy(bad.data() + 32, &crc, 4);
	}
	ExpectPakThrow(bad, "PXPK entry CRC");

	// Duplicate path counter.
	PakArchive dup;
	dup.Entries.push_back(longEntry);
	PakEntry second = longEntry;
	second.Path = "VERY/LONG/PATH/" + std::string(100, 'x') + "/SHADER.GLSL";
	dup.Entries.push_back(second);
	assert(CountDuplicateEntries(dup, 0) == 1);
	assert(CountDuplicateEntries(dup, 1) == 1);

	std::cout << "Extended PXPK compression, shader/normal maps, empty/long paths and corruption: OK\n";
}
}

int main()
{
	std::filesystem::remove_all(TestDirectory);
	std::filesystem::create_directories(TestDirectory);

	TestPathSafetyAndClassification();
	TestStandardPak();
	TestExtendedPxPak();

	std::filesystem::remove_all(TestDirectory);
	return 0;
}
