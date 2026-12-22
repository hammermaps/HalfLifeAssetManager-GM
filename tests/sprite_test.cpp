// Standalone SPR (Half-Life Sprite v2) format, conversion and metadata regression test.
// Build (from utils/hlam, after configuring the HLAM build):
// g++ -std=c++20 -O0 -g -fPIC -DFMT_HEADER_ONLY -Isrc/hlam \
//   -I../../build/hlam -I../../build/hlam/vcpkg_installed/x64-linux/include \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5 \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtGui \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtCore \
//   tests/sprite_test.cpp src/hlam/formats/spr/SpriteDocument.cpp \
//   src/hlam/formats/spr/SpriteIO.cpp src/hlam/formats/spr/SpriteConversion.cpp \
//   src/hlam/formats/IndexedImageConversion.cpp \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Core.so.5 \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Gui.so.5 \
//   -Wl,-rpath,$HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu -o sprite_test && ./sprite_test

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <QColor>
#include <QImage>

#include "application/AssetIO.hpp"
#include "formats/spr/SpriteConversion.hpp"
#include "formats/spr/SpriteDocument.hpp"
#include "formats/spr/SpriteIO.hpp"

using namespace spr;

namespace
{
const std::filesystem::path TestDirectory = std::filesystem::temp_directory_path() / "hlam_sprite_test";

void WriteU32(std::vector<std::uint8_t>& buffer, std::size_t offset, std::uint32_t value)
{
	for (int i = 0; i < 4; ++i)
	{
		buffer[offset + i] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF);
	}
}

void WriteI32(std::vector<std::uint8_t>& buffer, std::size_t offset, std::int32_t value)
{
	WriteU32(buffer, offset, static_cast<std::uint32_t>(value));
}

void WriteF32(std::vector<std::uint8_t>& buffer, std::size_t offset, float value)
{
	std::uint32_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	WriteU32(buffer, offset, bits);
}

std::vector<std::uint8_t> MakeSpriteBytes(int frameType, int width, int height, int originsX, int originsY,
	int intervalCount = 0, bool nonMonotonicIntervals = false)
{
	std::vector<std::uint8_t> bytes(40 + 2 + 256 * 3, 0);
	std::memcpy(bytes.data(), "IDSP", 4);
	WriteI32(bytes, 4, 2);
	WriteI32(bytes, 8, static_cast<int>(Orientation::Parallel));
	WriteI32(bytes, 12, static_cast<int>(TextureFormat::AlphaTest));
	WriteF32(bytes, 16, 10.0f);
	WriteI32(bytes, 20, width);
	WriteI32(bytes, 24, height);
	WriteI32(bytes, 28, 1);
	WriteF32(bytes, 32, 0.0f);
	WriteI32(bytes, 36, static_cast<int>(SyncType::Sync));
	bytes[40] = 0;
	bytes[41] = 1; // 256 colors little-endian

	const std::size_t paletteOffset = 42;
	for (int i = 0; i < 256; ++i)
	{
		bytes[paletteOffset + i * 3 + 0] = static_cast<std::uint8_t>(i);
		bytes[paletteOffset + i * 3 + 1] = static_cast<std::uint8_t>(255 - i);
		bytes[paletteOffset + i * 3 + 2] = static_cast<std::uint8_t>((i * 5) & 0xFF);
	}

	const std::size_t frameTypeOffset = bytes.size();
	bytes.resize(frameTypeOffset + 4);
	WriteI32(bytes, frameTypeOffset, frameType);

	const std::size_t frameOffset = bytes.size();
	bytes.resize(frameOffset + 16 + width * height);
	WriteI32(bytes, frameOffset, originsX);
	WriteI32(bytes, frameOffset + 4, originsY);
	WriteI32(bytes, frameOffset + 8, width);
	WriteI32(bytes, frameOffset + 12, height);
	for (int i = 0; i < width * height; ++i)
	{
		bytes[frameOffset + 16 + i] = static_cast<std::uint8_t>(i % 250);
	}

	if (intervalCount > 0)
	{
		// Convert the single frame into a group by rewriting the frame type and
		// prepending group count/intervals. Simplest: build a fresh group payload.
		bytes.resize(frameTypeOffset + 4);
		WriteI32(bytes, frameTypeOffset, frameType);
		const std::size_t groupOffset = bytes.size();
		bytes.resize(groupOffset + 4 + intervalCount * 4);
		WriteI32(bytes, groupOffset, intervalCount);
		for (int i = 0; i < intervalCount; ++i)
		{
			float interval = 0.25f * (i + 1);
			if (nonMonotonicIntervals && i == 1)
			{
				interval = 0.1f;
			}
			WriteF32(bytes, groupOffset + 4 + i * 4, interval);
		}
		for (int frameIndex = 0; frameIndex < intervalCount; ++frameIndex)
		{
			const std::size_t frameStart = bytes.size();
			bytes.resize(frameStart + 16 + width * height);
			WriteI32(bytes, frameStart, originsX);
			WriteI32(bytes, frameStart + 4, originsY);
			WriteI32(bytes, frameStart + 8, width);
			WriteI32(bytes, frameStart + 12, height);
			for (int i = 0; i < width * height; ++i)
			{
				bytes[frameStart + 16 + i] = static_cast<std::uint8_t>((i + frameIndex * 7) % 250);
			}
		}
	}

	return bytes;
}

QImage MakeTestImage(int width, int height, QColor opaqueColor)
{
	QImage image{width, height, QImage::Format_RGBA8888};
	image.fill(Qt::transparent);
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			if (x >= width / 4 && x < width * 3 / 4 && y >= height / 4 && y < height * 3 / 4)
			{
				image.setPixelColor(x, y, opaqueColor);
			}
		}
	}
	return image;
}

void TestReadWriteAndErrors()
{
	const auto bytes = MakeSpriteBytes(0, 16, 8, -8, 4);
	const auto path = TestDirectory / "basic.spr";
	{
		std::ofstream out{path, std::ios::binary};
		out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}
	const auto loaded = [&]()
	{
		FILE* file = std::fopen(path.string().c_str(), "rb");
		assert(file);
		try
		{
			auto document = LoadSpriteDocument(path, file);
			std::fclose(file);
			return document;
		}
		catch (...)
		{
			std::fclose(file);
			throw;
		}
	}();
	assert(loaded.Type == Orientation::Parallel);
	assert(loaded.Format == TextureFormat::AlphaTest);
	assert(std::fabs(loaded.BoundingRadius - 10.0f) < 0.001f);
	assert(loaded.Palette.ColorCount == 256);
	assert(loaded.Entries.size() == 1);
	assert(loaded.Entries[0].Type == FrameType::Single);
	assert(loaded.Entries[0].SingleFrame.OriginX == -8);
	assert(loaded.Entries[0].SingleFrame.OriginY == 4);
	const auto serialized = SerializeSpriteDocument(loaded);
	assert(serialized.size() == bytes.size());
	assert(std::memcmp(serialized.data(), bytes.data(), bytes.size()) == 0);

	// Group intervals roundtrip.
	const auto groupBytes = MakeSpriteBytes(1, 8, 8, -4, 4, 2);
	const auto groupPath = TestDirectory / "group.spr";
	{
		std::ofstream out{groupPath, std::ios::binary};
		out.write(reinterpret_cast<const char*>(groupBytes.data()), static_cast<std::streamsize>(groupBytes.size()));
	}
	FILE* groupFile = std::fopen(groupPath.string().c_str(), "rb");
	assert(groupFile);
	const auto groupDoc = LoadSpriteDocument(groupPath, groupFile);
	std::fclose(groupFile);
	assert(groupDoc.Entries.size() == 1);
	assert(groupDoc.Entries[0].Type == FrameType::Group);
	assert(groupDoc.Entries[0].Frames.size() == 2);
	assert(groupDoc.Entries[0].Intervals[0] == 0.25f);
	assert(groupDoc.Entries[0].Intervals[1] == 0.5f);
	const auto groupSerialized = SerializeSpriteDocument(groupDoc);
	assert(std::memcmp(groupSerialized.data(), groupBytes.data(), groupBytes.size()) == 0);

	// Corruptions must throw AssetException.
	auto expectThrow = [&](std::vector<std::uint8_t> bad, const char* label)
	{
		const auto badPath = TestDirectory / "bad.spr";
		std::ofstream out{badPath, std::ios::binary | std::ios::trunc};
		out.write(reinterpret_cast<const char*>(bad.data()), static_cast<std::streamsize>(bad.size()));
		out.close();
		FILE* file = std::fopen(badPath.string().c_str(), "rb");
		assert(file);
		bool threw = false;
		try
		{
			LoadSpriteDocument(badPath, file);
		}
		catch (const AssetException&)
		{
			threw = true;
		}
		std::fclose(file);
		if (!threw)
		{
			std::cerr << "Expected exception for: " << label << "\n";
		}
		assert(threw && label);
	};

	expectThrow({}, "empty");
	auto bad = bytes;
	bad[0] = 'X';
	expectThrow(bad, "bad ident");
	bad = bytes;
	WriteI32(bad, 4, 1);
	expectThrow(bad, "version 1");
	bad = bytes;
	WriteI32(bad, 8, 99);
	expectThrow(bad, "orientation");
	bad = bytes;
	WriteI32(bad, 12, 99);
	expectThrow(bad, "format");
	bad = bytes;
	WriteI32(bad, 20, 4);
	expectThrow(bad, "frame exceeds max");
	bad = bytes;
	WriteI32(bad, 28, 0);
	expectThrow(bad, "no entries");
	bad = bytes;
	bad[40] = 0;
	bad[41] = 0;
	expectThrow(bad, "palette count 0");
	bad = bytes;
	bad.resize(bad.size() - 4);
	expectThrow(bad, "truncated pixels");
	bad = bytes;
	WriteI32(bad, 40 + 2 + 256 * 3, 7);
	expectThrow(bad, "unknown frame type");
	bad = MakeSpriteBytes(1, 8, 8, -4, 4, 2, true);
	expectThrow(bad, "non-monotonic intervals");
	bad = MakeSpriteBytes(2, 8, 8, -4, 4, 2);
	expectThrow(bad, "angled needs 8 frames");

	// Angled group of 8 directions and trailing padding are preserved.
	auto angledBytes = MakeSpriteBytes(2, 8, 8, -4, 4, 8);
	angledBytes.insert(angledBytes.end(), {0xDE, 0xAD, 0xBE, 0xEF});
	const auto angledPath = TestDirectory / "angled.spr";
	{
		std::ofstream out{angledPath, std::ios::binary};
		out.write(reinterpret_cast<const char*>(angledBytes.data()), static_cast<std::streamsize>(angledBytes.size()));
	}
	FILE* angledFile = std::fopen(angledPath.string().c_str(), "rb");
	assert(angledFile);
	const auto angledDoc = LoadSpriteDocument(angledPath, angledFile);
	std::fclose(angledFile);
	assert(angledDoc.Entries.size() == 1 && angledDoc.Entries[0].Type == FrameType::Angled);
	assert(angledDoc.Entries[0].Frames.size() == 8);
	assert(angledDoc.TrailingData.size() == 4);
	const auto angledSerialized = SerializeSpriteDocument(angledDoc);
	assert(angledSerialized.size() == angledBytes.size());
	assert(std::memcmp(angledSerialized.data(), angledBytes.data(), angledBytes.size()) == 0);

	// Real game sprites: parse and exact byte roundtrip.
	const std::filesystem::path spritesDir = std::filesystem::path{".."} / ".." / "game_dir" / "sprites";
	if (std::filesystem::exists(spritesDir))
	{
		std::size_t checked = 0;
		for (const auto& entry : std::filesystem::recursive_directory_iterator{spritesDir})
		{
			if (entry.path().extension() != ".spr")
			{
				continue;
			}

			FILE* file = std::fopen(entry.path().string().c_str(), "rb");
			assert(file);
			try
			{
				auto document = LoadSpriteDocument(entry.path(), file);
				std::fclose(file);
				file = nullptr;
				const auto outBytes = SerializeSpriteDocument(document);
				std::ifstream in{entry.path(), std::ios::binary};
				std::vector<std::uint8_t> original((std::istreambuf_iterator<char>(in)), {});
				assert(outBytes.size() == original.size());
				assert(std::memcmp(outBytes.data(), original.data(), original.size()) == 0);
				++checked;
			}
			catch (const std::exception& e)
			{
				if (file)
				{
					std::fclose(file);
				}
				std::cerr << "Real sprite failed: " << entry.path() << ": " << e.what() << "\n";
				std::abort();
			}
		}
		assert(checked > 0);
		std::cout << "Real sprite roundtrip: " << checked << " files OK\n";
	}

	std::cout << "SPR read/write and corruption handling: OK\n";
}

void TestConversionsAndMetadata()
{
	const QImage first = MakeTestImage(32, 16, QColor(240, 40, 40, 255));
	const QImage second = MakeTestImage(16, 24, QColor(40, 80, 230, 255));

	SpriteImportOptions options;
	options.Format = TextureFormat::AlphaTest;
	options.OneGroup = true;
	options.GroupInterval = 0.25f;
	options.FitToCommonCanvas = true;
	auto result = ConvertImagesToNewSprite({first, second}, options);
	assert(result.Error.empty());
	assert(result.Document.Entries.size() == 1);
	assert(result.Document.Entries[0].Type == FrameType::Group);
	assert(result.Document.Entries[0].Frames.size() == 2);
	assert(result.Document.Entries[0].Intervals[0] == 0.25f);
	assert(result.Document.Entries[0].Intervals[1] == 0.5f);
	assert(result.Document.MaxWidth == 32 && result.Document.MaxHeight == 24);
	assert(result.Document.Entries[0].Frames[0].Width == 32 && result.Document.Entries[0].Frames[0].Height == 24);
	assert(result.Document.Entries[0].Frames[0].OriginX == -16 && result.Document.Entries[0].Frames[0].OriginY == 12);
	const auto decoded = DecodeSpriteFrameToQImage(result.Document, result.Document.Entries[0].Frames[0]);
	assert(qAlpha(decoded.pixel(0, 0)) == 0);
	assert(qAlpha(decoded.pixel(16, 12)) == 255);
	assert(qRed(decoded.pixel(16, 12)) > 150);
	const auto serialized = SerializeSpriteDocument(result.Document);
	assert(!serialized.empty());

	// IndexAlpha stores alpha in pixels and tint in palette entry 255.
	SpriteImportOptions indexAlphaOptions = options;
	indexAlphaOptions.Format = TextureFormat::IndexAlpha;
	indexAlphaOptions.OneGroup = false;
	indexAlphaOptions.FitToCommonCanvas = false;
	auto indexAlpha = ConvertImagesToNewSprite({first}, indexAlphaOptions);
	assert(indexAlpha.Error.empty());
	assert(indexAlpha.Document.Entries.size() == 1);
	const auto& iaFrame = indexAlpha.Document.Entries[0].SingleFrame;
	assert(iaFrame.Pixels[0] == 0);
	assert(iaFrame.Pixels[static_cast<std::size_t>(iaFrame.Height / 2) * iaFrame.Width + iaFrame.Width / 2] == 255);
	const auto iaDecoded = DecodeSpriteFrameToQImage(indexAlpha.Document, iaFrame);
	assert(qAlpha(iaDecoded.pixel(0, 0)) == 0);
	assert(qAlpha(iaDecoded.pixel(iaFrame.Width / 2, iaFrame.Height / 2)) == 255);

	// Existing palette import keeps the palette and AlphaTest transparency.
	SpriteImportOptions existingOptions;
	existingOptions.AlphaThreshold = 128;
	std::string error;
	auto newFrames = ConvertImagesUsingDocumentPalette({second}, result.Document, existingOptions, &error);
	assert(error.empty());
	assert(newFrames.size() == 1);
	assert(newFrames[0].Pixels[0] == 255);
	assert(newFrames[0].OriginX == -8 && newFrames[0].OriginY == 12);

	// Normal mode makes transparent pixels opaque black.
	SpriteImportOptions normalOptions = options;
	normalOptions.Format = TextureFormat::Normal;
	normalOptions.OneGroup = false;
	auto normal = ConvertImagesToNewSprite({first}, normalOptions);
	assert(normal.Error.empty());
	const auto normalDecoded = DecodeSpriteFrameToQImage(normal.Document, normal.Document.Entries[0].SingleFrame);
	assert(qAlpha(normalDecoded.pixel(0, 0)) == 255);
	assert(qRed(normalDecoded.pixel(0, 0)) < 20 && qGreen(normalDecoded.pixel(0, 0)) < 20 && qBlue(normalDecoded.pixel(0, 0)) < 20);

	// Export sequence + metadata, then re-import and verify order/origins/groups.
	const auto exportDir = TestDirectory / "exported";
	const auto grouped = result.Document;
	assert(ExportSpriteFramesToDirectory(grouped, exportDir, &error));
	assert(error.empty());
	const auto metadata = LoadSpriteExportMetadata(exportDir);
	assert(metadata.Present);
	assert(metadata.Entries.size() == 1);
	std::vector<QImage> exportedImages;
	for (const auto& entry : metadata.Entries)
	{
		for (const auto& frame : entry.Frames)
		{
			QImage image{QString::fromStdString((exportDir / frame.FileName).string())};
			assert(!image.isNull());
			exportedImages.push_back(std::move(image));
		}
	}
	SpriteImportOptions reimportOptions;
	reimportOptions.Format = TextureFormat::AlphaTest;
	auto reimported = ConvertImagesToNewSprite(exportedImages, reimportOptions);
	assert(reimported.Error.empty());
	assert(ApplySpriteImportMetadata(reimported.Document, metadata, &error));
	assert(error.empty());
	assert(reimported.Document.Entries.size() == 1);
	assert(reimported.Document.Entries[0].Type == FrameType::Group);
	assert(reimported.Document.Entries[0].Frames.size() == 2);
	assert(reimported.Document.Entries[0].Intervals[0] == 0.25f);
	assert(reimported.Document.Entries[0].Intervals[1] == 0.5f);
	assert(reimported.Document.Entries[0].Frames[0].OriginX == -16);
	assert(reimported.Document.Entries[0].Frames[0].OriginY == 12);

	// Every orientation and texture format serializes and reloads.
	for (int orientationValue = 0; orientationValue <= static_cast<int>(Orientation::ParallelOriented); ++orientationValue)
	{
		for (int formatValue = 0; formatValue <= static_cast<int>(TextureFormat::AlphaTest); ++formatValue)
		{
			SpriteImportOptions allOptions;
			allOptions.Type = static_cast<Orientation>(orientationValue);
			allOptions.Format = static_cast<TextureFormat>(formatValue);
			allOptions.Sync = orientationValue % 2 == 0 ? SyncType::Sync : SyncType::Random;
			auto converted = ConvertImagesToNewSprite({first}, allOptions);
			assert(converted.Error.empty());
			const auto bytes = SerializeSpriteDocument(converted.Document);
			const auto allPath = TestDirectory / "all_formats.spr";
			{
				std::ofstream out{allPath, std::ios::binary | std::ios::trunc};
				out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			}
			FILE* allFile = std::fopen(allPath.string().c_str(), "rb");
			assert(allFile);
			const auto reloadedAll = LoadSpriteDocument(allPath, allFile);
			std::fclose(allFile);
			assert(reloadedAll.Type == static_cast<Orientation>(orientationValue));
			assert(reloadedAll.Format == static_cast<TextureFormat>(formatValue));
			assert(reloadedAll.Sync == allOptions.Sync);
		}
	}

	// Save/load via file API.
	const auto savedPath = TestDirectory / "saved.spr";
	SaveSpriteDocument(savedPath, reimported.Document);
	FILE* file = std::fopen(savedPath.string().c_str(), "rb");
	assert(file);
	const auto reloaded = LoadSpriteDocument(savedPath, file);
	std::fclose(file);
	assert(reloaded.Entries.size() == 1);
	assert(reloaded.Entries[0].Intervals == reimported.Document.Entries[0].Intervals);
	assert(reloaded.Entries[0].Frames[0].OriginX == -16);

	std::cout << "SPR imports, palette reuse, metadata and file saving: OK\n";
}
}

int main()
{
	std::filesystem::remove_all(TestDirectory);
	std::filesystem::create_directories(TestDirectory);

	TestReadWriteAndErrors();
	TestConversionsAndMetadata();

	std::filesystem::remove_all(TestDirectory);
	return 0;
}
