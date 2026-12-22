// Standalone WAD3 format and conversion regression test.
// Build (from utils/hlam, after configuring the HLAM build):
// g++ -std=c++20 -O0 -g -fPIC -DFMT_HEADER_ONLY -Isrc/hlam \
//   -I../../build/hlam -I../../build/hlam/vcpkg_installed/x64-linux/include \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5 \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtGui \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtCore \
//   tests/wad3_test.cpp src/hlam/formats/wad/WadArchive.cpp \
//   src/hlam/formats/wad/WadIO.cpp src/hlam/formats/wad/WadTextureConversion.cpp \
//   src/hlam/formats/IndexedImageConversion.cpp src/hlam/utility/IOUtils.cpp \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Core.so.5 \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Gui.so.5 \
//   -Wl,-rpath,$HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu -o wad3_test && ./wad3_test

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include <QImage>

#include "application/AssetIO.hpp"
#include "formats/wad/WadArchive.hpp"
#include "formats/wad/WadIO.hpp"
#include "formats/wad/WadTextureConversion.hpp"

using namespace wad;

namespace
{
const std::filesystem::path TestDirectory = std::filesystem::temp_directory_path() / "hlam_wad3_test";

void WriteU32(std::vector<std::uint8_t>& buffer, std::size_t offset, std::uint32_t value)
{
	for (int i = 0; i < 4; ++i)
	{
		buffer[offset + i] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF);
	}
}

void WriteU16(std::vector<std::uint8_t>& buffer, std::size_t offset, std::uint16_t value)
{
	buffer[offset + 0] = static_cast<std::uint8_t>(value & 0xFF);
	buffer[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

std::vector<std::uint8_t> MakeMiptexLump(
	const std::string& name, int width, int height, std::uint8_t basePixel, std::uint8_t transparentPixel)
{
	assert(width >= 8 && height >= 8);
	const std::size_t mipSizes[4] = {
		static_cast<std::size_t>(width) * height,
		static_cast<std::size_t>(width >> 1) * (height >> 1),
		static_cast<std::size_t>(width >> 2) * (height >> 2),
		static_cast<std::size_t>(width >> 3) * (height >> 3),
	};

	std::vector<std::uint8_t> lump(40, 0);
	std::memcpy(lump.data(), name.data(), std::min<std::size_t>(name.size(), 15));

	WriteU32(lump, 16, width);
	WriteU32(lump, 20, height);

	std::uint32_t offset = 40;
	for (int level = 0; level < 4; ++level)
	{
		WriteU32(lump, 24 + level * 4, offset);
		offset += static_cast<std::uint32_t>(mipSizes[level]);
	}

	for (int level = 0; level < 4; ++level)
	{
		const auto [levelWidth, levelHeight] = std::pair{width >> level, height >> level};
		const std::size_t start = lump.size();
		lump.resize(start + mipSizes[level], basePixel);

		if (!name.empty() && name[0] == '{')
		{
			lump[start] = transparentPixel;
			if (levelWidth > 1 && levelHeight > 1)
			{
				lump[start + 1] = transparentPixel;
			}
		}
	}

	const std::size_t paletteSizeOffset = lump.size();
	lump.resize(paletteSizeOffset + 2, 0);
	WriteU16(lump, paletteSizeOffset, 256);

	const std::size_t paletteOffset = lump.size();
	lump.resize(paletteOffset + 768, 0);

	for (int i = 0; i < 256; ++i)
	{
		lump[paletteOffset + i * 3 + 0] = static_cast<std::uint8_t>(i);
		lump[paletteOffset + i * 3 + 1] = static_cast<std::uint8_t>(255 - i);
		lump[paletteOffset + i * 3 + 2] = static_cast<std::uint8_t>((i * 3) & 0xFF);
	}

	lump[paletteOffset + 0 * 3 + 0] = 10;
	lump[paletteOffset + 0 * 3 + 1] = 20;
	lump[paletteOffset + 0 * 3 + 2] = 30;
	lump[paletteOffset + 1 * 3 + 0] = 200;
	lump[paletteOffset + 1 * 3 + 1] = 100;
	lump[paletteOffset + 1 * 3 + 2] = 50;
	lump[paletteOffset + 255 * 3 + 0] = 0;
	lump[paletteOffset + 255 * 3 + 1] = 255;
	lump[paletteOffset + 255 * 3 + 2] = 0;

	return lump;
}

struct RawLump
{
	std::string Name;
	std::uint8_t Type = TypeMipTexture;
	std::uint8_t Attribs = 0;
	std::vector<std::uint8_t> Data;
};

std::vector<std::uint8_t> BuildWad(const std::vector<RawLump>& lumps)
{
	std::vector<std::uint8_t> output(12, 0);
	output[0] = 'W';
	output[1] = 'A';
	output[2] = 'D';
	output[3] = '3';

	struct Entry
	{
		std::uint32_t Offset = 0;
		std::uint32_t Size = 0;
		std::uint8_t Type = 0;
		std::uint8_t Attribs = 0;
		std::string Name;
	};

	std::vector<Entry> entries;

	for (const auto& lump : lumps)
	{
		while ((output.size() & 3) != 0)
		{
			output.push_back(0);
		}

		Entry entry;
		entry.Offset = static_cast<std::uint32_t>(output.size());
		entry.Size = static_cast<std::uint32_t>(lump.Data.size());
		entry.Type = lump.Type;
		entry.Attribs = lump.Attribs;
		entry.Name = lump.Name;
		output.insert(output.end(), lump.Data.begin(), lump.Data.end());
		entries.push_back(std::move(entry));
	}

	while ((output.size() & 3) != 0)
	{
		output.push_back(0);
	}

	const std::uint32_t directoryOffset = static_cast<std::uint32_t>(output.size());
	WriteU32(output, 4, static_cast<std::uint32_t>(entries.size()));
	WriteU32(output, 8, directoryOffset);

	for (const auto& entry : entries)
	{
		const std::size_t start = output.size();
		output.resize(start + 32, 0);
		WriteU32(output, start + 0, entry.Offset);
		WriteU32(output, start + 4, entry.Size);
		WriteU32(output, start + 8, entry.Size);
		output[start + 12] = entry.Type;
		output[start + 13] = entry.Attribs;
		std::memcpy(output.data() + start + 16, entry.Name.data(), std::min<std::size_t>(entry.Name.size(), 16));
	}

	return output;
}

void WriteFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes)
{
	std::ofstream file{path, std::ios::binary};
	assert(file);
	file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
	assert(file);
}

std::vector<std::byte> ReadBytes(const std::filesystem::path& path)
{
	std::ifstream file{path, std::ios::binary | std::ios::ate};
	assert(file);
	const auto size = file.tellg();
	file.seekg(0);
	std::vector<std::byte> result(static_cast<std::size_t>(size));
	file.read(reinterpret_cast<char*>(result.data()), size);
	assert(file);
	return result;
}

WadArchive LoadFile(const std::filesystem::path& path)
{
	FILE* file = std::fopen(path.string().c_str(), "rb");
	assert(file);
	auto result = LoadWadArchive(path, file);
	std::fclose(file);
	return result;
}

void TestReadWriteRoundtrip()
{
	const auto maskedLump = MakeMiptexLump("{mask", 16, 16, 0, 255);
	const auto wallLump = MakeMiptexLump("wall", 32, 16, 1, 255);
	const std::vector<std::uint8_t> unsupportedData{'h', 'e', 'l', 'l', 'o'};

	const std::vector<RawLump> lumps{
		RawLump{"{mask", TypeMipTexture, 0, maskedLump},
		RawLump{"wall", TypeMipTexture, 0, wallLump},
		RawLump{"raw42", TypeGfxPicture, AttributeReadOnly, unsupportedData},
	};

	const auto fixturePath = TestDirectory / "fixture.wad";
	WriteFile(fixturePath, BuildWad(lumps));

	auto archive = LoadFile(fixturePath);
	assert(archive.Lumps.size() == 3);
	assert(archive.Lumps[0].Name == "{mask");
	assert(archive.Lumps[0].IsEditableTexture());
	assert(archive.Lumps[0].Texture->Width == 16 && archive.Lumps[0].Texture->Height == 16);
	assert(archive.Lumps[0].Texture->IsMasked());
	assert(archive.Lumps[0].Texture->Mipmaps[0].size() == 256);
	assert(archive.Lumps[0].Texture->Mipmaps[1].size() == 64);
	assert(archive.Lumps[0].Texture->Mipmaps[2].size() == 16);
	assert(archive.Lumps[0].Texture->Mipmaps[3].size() == 4);
	assert(archive.Lumps[0].Texture->Mipmaps[0][0] == 255);
	assert(archive.Lumps[0].Texture->Palette[0].R == 10 && archive.Lumps[0].Texture->Palette[1].G == 100);
	assert(archive.Lumps[1].IsEditableTexture());
	assert(archive.Lumps[1].Texture->Width == 32 && archive.Lumps[1].Texture->Height == 16);
	assert(!archive.Lumps[2].Texture.has_value());
	assert(archive.Lumps[2].Type == TypeGfxPicture);
	assert(archive.Lumps[2].Attribs == AttributeReadOnly);
	assert(archive.Lumps[2].RawData.size() == unsupportedData.size());

	const auto savedPath = TestDirectory / "roundtrip.wad";
	SaveWadArchive(savedPath, archive);

	auto reloaded = LoadFile(savedPath);
	assert(reloaded.Lumps.size() == 3);
	assert(reloaded.Lumps[0].IsEditableTexture());
	assert(reloaded.Lumps[0].Texture->Mipmaps == archive.Lumps[0].Texture->Mipmaps);
	assert(std::memcmp(reloaded.Lumps[0].Texture->Palette.AsByteArray(),
		archive.Lumps[0].Texture->Palette.AsByteArray(), 768) == 0);
	assert(reloaded.Lumps[1].Texture->Mipmaps == archive.Lumps[1].Texture->Mipmaps);
	assert(reloaded.Lumps[2].Name == "raw42");
	assert(reloaded.Lumps[2].Type == TypeGfxPicture);
	assert(reloaded.Lumps[2].Attribs == AttributeReadOnly);
	assert(reloaded.Lumps[2].RawData == archive.Lumps[2].RawData);

	// Empty archives must roundtrip as well.
	const auto emptyPath = TestDirectory / "empty.wad";
	CreateEmptyWadArchive(emptyPath);
	auto empty = LoadFile(emptyPath);
	assert(empty.Lumps.empty());

	std::cout << "Read/write roundtrip: OK\n";
}

void TestCorruptAndPartialFiles()
{
	auto expectThrow = [](const std::filesystem::path& path)
	{
		try
		{
			LoadFile(path);
		}
		catch (const AssetException&)
		{
			return;
		}

		assert(false && "Expected AssetException");
	};

	{
		const auto path = TestDirectory / "wad2.wad";
		WriteFile(path, {'W', 'A', 'D', '2', 0, 0, 0, 0, 12, 0, 0, 0});
		expectThrow(path);
	}

	{
		const auto path = TestDirectory / "truncated.wad";
		WriteFile(path, {'W', 'A', 'D', '3', 1});
		expectThrow(path);
	}

	{
		const auto path = TestDirectory / "bad_directory.wad";
		auto bytes = BuildWad({});
		WriteU32(bytes, 4, 1);
		WriteU32(bytes, 8, 0x7FFFFFFF);
		WriteFile(path, bytes);
		expectThrow(path);
	}

	// One invalid directory entry must not hide the valid texture after it.
	{
		const auto validLump = MakeMiptexLump("texture01", 16, 16, 0, 255);
		const auto fixture = BuildWad({RawLump{"texture01", TypeMipTexture, 0, validLump}});

		auto bytes = fixture;
		const std::uint32_t directoryOffset = static_cast<std::uint32_t>(
			bytes[8] | (bytes[9] << 8) | (bytes[10] << 16) | (bytes[11] << 24));

		// Add a second directory entry pointing outside the file.
		bytes.resize(directoryOffset + 64, 0);
		WriteU32(bytes, 4, 2);
		WriteU32(bytes, directoryOffset + 32 + 0, 0x7FFFFFF0);
		WriteU32(bytes, directoryOffset + 32 + 4, 100);
		WriteU32(bytes, directoryOffset + 32 + 8, 100);
		bytes[directoryOffset + 32 + 12] = TypeMipTexture;
		const char* badName = "broken";
		std::memcpy(bytes.data() + directoryOffset + 32 + 16, badName, std::strlen(badName));

		const auto path = TestDirectory / "partial_bad_dir.wad";
		WriteFile(path, bytes);

		auto archive = LoadFile(path);
		assert(archive.Lumps.size() == 2);
		assert(archive.Lumps[0].IsEditableTexture());
		assert(archive.Lumps[0].Name == "texture01");
		assert(!archive.Lumps[1].Texture.has_value());
		assert(!archive.Lumps[1].Error.empty());

		bool threw = false;
		try
		{
			SaveWadArchive(TestDirectory / "should_fail.wad", archive);
		}
		catch (const AssetException&)
		{
			threw = true;
		}

		assert(threw);

		archive.Lumps.pop_back();
		SaveWadArchive(TestDirectory / "fixed.wad", archive);
		assert(LoadFile(TestDirectory / "fixed.wad").Lumps.size() == 1);
	}

	// Malformed miptex data must be preserved and reported, not crash.
	{
		auto lump = MakeMiptexLump("brokenmip", 16, 16, 0, 255);
		WriteU32(lump, 24, 0x7FFFFFFF);
		const auto path = TestDirectory / "bad_miptex.wad";
		WriteFile(path, BuildWad({RawLump{"brokenmip", TypeMipTexture, 0, lump}}));

		auto archive = LoadFile(path);
		assert(archive.Lumps.size() == 1);
		assert(!archive.Lumps[0].Texture.has_value());
		assert(!archive.Lumps[0].Error.empty());
		assert(archive.Lumps[0].RawData.size() == lump.size());

		const auto savedPath = TestDirectory / "bad_miptex_saved.wad";
		SaveWadArchive(savedPath, archive);

		auto reloaded = LoadFile(savedPath);
		assert(reloaded.Lumps.size() == 1);
		assert(reloaded.Lumps[0].RawData.size() == lump.size());
		assert(!reloaded.Lumps[0].Error.empty());
	}

	// Duplicate names are reported but all entries remain available.
	{
		const auto a = MakeMiptexLump("dup", 16, 16, 0, 255);
		const auto b = MakeMiptexLump("DUP", 16, 16, 1, 255);
		const auto path = TestDirectory / "duplicates.wad";
		WriteFile(path, BuildWad({RawLump{"dup", TypeMipTexture, 0, a}, RawLump{"DUP", TypeMipTexture, 0, b}}));

		auto archive = LoadFile(path);
		assert(archive.Lumps.size() == 2);
		assert(archive.Lumps[0].IsEditableTexture() && archive.Lumps[1].IsEditableTexture());
		assert(FindDuplicateLumpIndices(archive).size() == 2);
		assert(!archive.Warnings.empty());
		assert(!CollectWadSaveWarnings(archive).empty());
	}

	std::cout << "Corrupt/partial file handling: OK\n";
}

void TestNamesAndPaletteEditing()
{
	assert(IsWadLumpNameValid("wall"));
	assert(IsWadLumpNameValid("{fence"));
	assert(IsWadLumpNameValid("123456789012345"));
	assert(!IsWadLumpNameValid(""));
	assert(!IsWadLumpNameValid("1234567890123456"));
	assert(!IsWadLumpNameValid("bad name"));
	assert(!IsWadLumpNameValid("bad/name"));

	WadArchive archive;
	{
		WadLump lump;
		lump.Name = "wall";
		lump.Texture = WadTexture{};
		lump.Texture->Name = "wall";
		lump.Texture->Width = 16;
		lump.Texture->Height = 16;
		for (auto& mip : lump.Texture->Mipmaps)
		{
			mip.resize(16 * 16);
		}
		lump.Texture->Palette[0] = graphics::RGB24{10, 20, 30};
		lump.Texture->Palette[255] = graphics::RGB24{0, 255, 0};
		archive.Lumps.push_back(std::move(lump));
	}

	assert(MakeUniqueWadTextureName(archive, "wall") == "wall_1");
	assert(MakeUniqueWadTextureName(archive, "{wall") == "{wall");
	assert(MakeWadTextureNameFromSource("My Texture#1", false) == "My_Texture#1");
	assert(MakeWadTextureNameFromSource("my texture", true)[0] == '{');

	auto texture = archive.Lumps[0].Texture;
	texture->Width = 16;
	texture->Height = 16;
	texture->Mipmaps[0].assign(16 * 16, 0);
	assert(texture->RegenerateMipmaps());
	for (int level = 0; level < 4; ++level)
	{
		const auto [w, h] = texture->GetMipDimensions(level);
		assert(texture->Mipmaps[level].size() == static_cast<std::size_t>(w) * h);
		assert(texture->Mipmaps[level][0] == 0);
	}

	std::cout << "Names, palette and mipmap generation: OK\n";
}

void TestImageConversion()
{
	QImage image{16, 16, QImage::Format_RGBA8888};
	image.fill(Qt::transparent);

	for (int y = 0; y < 16; ++y)
	{
		for (int x = 0; x < 16; ++x)
		{
			if (x < 8 && y < 8)
			{
				image.setPixelColor(x, y, QColor{200, 40, 20, 255});
			}
			else if (x >= 8 && y < 8)
			{
				image.setPixelColor(x, y, QColor{20, 180, 60, 255});
			}
			else if (x < 8)
			{
				image.setPixelColor(x, y, QColor{25, 40, 220, 255});
			}
			else
			{
				image.setPixelColor(x, y, QColor{0, 0, 0, 0});
			}
		}
	}

	WadTextureImportOptions options;
	options.Masked = true;
	options.Quantization = QuantizationMode::Quality;
	options.Dither = false;

	auto result = ConvertImageToWadTexture(image, "{test", options);
	assert(result.Texture.has_value());
	assert(result.Error.empty());
	const auto& texture = *result.Texture;
	assert(texture.Name == "{test");
	assert(texture.Width == 16 && texture.Height == 16);
	assert(texture.IsMasked());
	assert(texture.Mipmaps[0].size() == 256);
	assert(texture.Mipmaps[1].size() == 64);
	assert(texture.Mipmaps[2].size() == 16);
	assert(texture.Mipmaps[3].size() == 4);
	assert(texture.Mipmaps[0][15 * 16 + 15] == 255);
	assert(texture.Mipmaps[0][0] != 255);
	assert(texture.Palette[255].G == 255);

	// Roundtrip through disk.
	WadArchive archive;
	WadLump lump;
	lump.Name = texture.Name;
	lump.Type = TypeMipTexture;
	lump.Texture = texture;
	archive.Lumps.push_back(std::move(lump));
	const auto path = TestDirectory / "converted.wad";
	SaveWadArchive(path, archive);
	const auto reloaded = LoadFile(path);
	assert(reloaded.Lumps.size() == 1);
	assert(reloaded.Lumps[0].IsEditableTexture());
	assert(reloaded.Lumps[0].Texture->Mipmaps == texture.Mipmaps);

	const QImage decoded = ConvertWadTextureToQImage(*reloaded.Lumps[0].Texture, 0);
	assert(!decoded.isNull());
	assert(qAlpha(decoded.pixel(15, 15)) == 0);
	assert(qAlpha(decoded.pixel(0, 0)) == 255);
	assert(qRed(decoded.pixel(0, 0)) > 150 && qGreen(decoded.pixel(0, 0)) < 100);

	// Fast quantization and dithering paths.
	options.Quantization = QuantizationMode::Fast;
	options.Masked = false;
	auto fast = ConvertImageToWadTexture(image, "fast", options);
	assert(fast.Texture.has_value());
	assert(!fast.Texture->IsMasked());
	assert(fast.Texture->Width == 16 && fast.Texture->Height == 16);

	options.Quantization = QuantizationMode::Quality;
	options.Dither = true;
	auto dithered = ConvertImageToWadTexture(image, "{dither", options);
	assert(dithered.Texture.has_value());
	assert(dithered.Texture->Width == 16 && dithered.Texture->Height == 16);

	// Invalid dimensions are rejected unless resizing is enabled.
	QImage small{12, 12, QImage::Format_RGBA8888};
	small.fill(QColor{100, 100, 100, 255});
	WadTextureImportOptions noResize;
	auto rejected = ConvertImageToWadTexture(small, "small", noResize);
	assert(!rejected.Texture.has_value());
	assert(!rejected.Error.empty());

	WadTextureImportOptions resize = noResize;
	resize.ResizeToValidDimensions = true;
	auto resized = ConvertImageToWadTexture(small, "small", resize);
	assert(resized.Texture.has_value());
	assert(resized.Resized);
	assert(resized.Texture->Width == 16 && resized.Texture->Height == 16);

	// Invalid name is rejected.
	auto invalidName = ConvertImageToWadTexture(image, "bad name", noResize);
	assert(!invalidName.Texture.has_value());
	assert(!invalidName.Error.empty());

	std::cout << "Image conversion, transparency and mipmaps: OK\n";
}
}

int main()
{
	std::filesystem::remove_all(TestDirectory);
	std::filesystem::create_directories(TestDirectory);

	TestReadWriteRoundtrip();
	TestCorruptAndPartialFiles();
	TestNamesAndPaletteEditing();
	TestImageConversion();

	std::filesystem::remove_all(TestDirectory);
	return 0;
}
