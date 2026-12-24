// Standalone GoldSrc BSP reader regression test.
// Build (from utils/hlam):
// g++ -std=c++20 -O0 -g -fPIC -DFMT_HEADER_ONLY -Isrc/hlam \
//   -I../../build/hlam -I../../build/hlam/vcpkg_installed/x64-linux/include \
//   -I../../build/hlam/vcpkg_installed/x64-linux/include/miniz -DMINIZ_STATIC_DEFINE \
//   tests/bsp_test.cpp src/hlam/formats/bsp/BspFile.cpp \
//   src/hlam/formats/bsp/BspWorldBuilder.cpp src/hlam/formats/pak/Lz4Container.cpp \
//   ../../build/hlam/vcpkg_installed/x64-linux/lib/libminiz.a ../../build/hlam/vcpkg_installed/x64-linux/lib/liblz4.a \
//   -o bsp_test && ./bsp_test

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "application/AssetIO.hpp"
#include "formats/bsp/BspFile.hpp"
#include "formats/bsp/BspFileFormat.hpp"
#include "formats/bsp/BspWorldBuilder.hpp"
#include "formats/pak/Lz4Container.hpp"

#include <cstdio>

namespace
{
const std::filesystem::path TestDirectory = std::filesystem::temp_directory_path() / "hlam_bsp_test";

using Bytes = std::vector<std::byte>;

template<typename T>
void Append(Bytes& out, const T& value)
{
	const auto* raw = reinterpret_cast<const std::byte*>(&value);
	out.insert(out.end(), raw, raw + sizeof(T));
}

void AppendText(Bytes& out, std::string_view text)
{
	const auto* raw = reinterpret_cast<const std::byte*>(text.data());
	out.insert(out.end(), raw, raw + text.size());
}

void Align4(Bytes& out)
{
	while (out.size() % 4 != 0)
	{
		out.push_back(std::byte{0});
	}
}

struct FixtureOptions
{
	std::int32_t Version{bsp::BspVersion::Goldsource};
	std::string Entities{
		"{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
		"{\n\"classname\" \"info_player_start\"\n\"origin\" \"64 -128 36\"\n}\n"};
	std::string TextureName{"test"};
	std::uint32_t TextureWidth{16};
	std::uint32_t TextureHeight{16};
	bool IncludeTexture{true};
	bool UnusedTextureSlot{false};
	std::size_t TrailingData{0};
	std::size_t PlaneLumpExtraBytes{0};
	/** @brief Adds a six-sided face so the world builder can be exercised. */
	bool IncludeGeometry{false};
	bool ExternalTexture{false};
};

void WriteFile(const std::filesystem::path& path, const Bytes& data)
{
	std::ofstream out{path, std::ios::binary | std::ios::trunc};
	out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

/**
*\t@brief Builds a minimal but structurally valid BSP with entities, one texture and one model.
*/
Bytes BuildBsp(const FixtureOptions& options)
{
	Bytes body;

	std::array<bsp::Lump, bsp::HeaderLumpCount> lumps{};

	const auto addLump = [&](bsp::LumpIndex index, const Bytes& data)
	{
		Align4(body);

		auto& lump = lumps[static_cast<std::size_t>(index)];

		lump.FileOffset = static_cast<std::int32_t>(sizeof(bsp::Header) + body.size());
		lump.FileLength = static_cast<std::int32_t>(data.size());

		body.insert(body.end(), data.begin(), data.end());
	};

	{
		Bytes entities;
		AppendText(entities, options.Entities);
		entities.push_back(std::byte{0});
		addLump(bsp::LumpIndex::Entities, entities);
	}

	{
		Bytes planes;

		for (int i = 0; i < 2; ++i)
		{
			bsp::Plane plane;
			plane.Normal[0] = 1.0f;
			plane.Dist = static_cast<float>(i);
			Append(planes, plane);
		}

		for (std::size_t i = 0; i < options.PlaneLumpExtraBytes; ++i)
		{
			planes.push_back(std::byte{0});
		}

		addLump(bsp::LumpIndex::Planes, planes);
	}

	{
		Bytes textures;

		const std::int32_t textureCount = options.UnusedTextureSlot ? 2 : 1;

		Append(textures, textureCount);

		Bytes textureData;

		if (options.IncludeTexture)
		{
			bsp::MipTexture miptex;
			std::memcpy(miptex.Name, options.TextureName.data(),
				std::min<std::size_t>(options.TextureName.size(), sizeof(miptex.Name)));

			miptex.Width = options.TextureWidth;
			miptex.Height = options.TextureHeight;

			// Header followed by the four mip levels, like the compiler writes it.
			Bytes mips;

			const auto base = static_cast<std::uint32_t>(sizeof(bsp::MipTexture));

			std::uint32_t offset = base;

			for (int level = 0; level < bsp::MipLevelCount; ++level)
			{
				miptex.MipOffsets[level] = options.ExternalTexture ? 0 : offset;

				const auto width = std::max<std::uint32_t>(1, options.TextureWidth >> level);
				const auto height = std::max<std::uint32_t>(1, options.TextureHeight >> level);

				offset += width * height;
			}

			Append(textureData, miptex);

			for (int level = 0; level < bsp::MipLevelCount && !options.ExternalTexture; ++level)
			{
				const auto width = std::max<std::uint32_t>(1, options.TextureWidth >> level);
				const auto height = std::max<std::uint32_t>(1, options.TextureHeight >> level);

				textureData.resize(textureData.size() + width * height, std::byte{0x5A});
			}
		}

		// Entry offsets are relative to the start of the texture lump.
		const std::int32_t firstOffset = static_cast<std::int32_t>(
			sizeof(std::int32_t) + textureCount * sizeof(std::int32_t));

		Append(textures, firstOffset);

		if (options.UnusedTextureSlot)
		{
			// Second slot is unused (negative offset) and must keep its index.
			Append(textures, std::int32_t{-1});
		}

		textures.insert(textures.end(), textureData.begin(), textureData.end());

		addLump(bsp::LumpIndex::Textures, textures);
	}

	{
		Bytes models;

		bsp::Model model;
		model.Mins[0] = -1024.0f;
		model.Maxs[0] = 1024.0f;
		model.VisLeafs = 42;
		model.FirstFace = 0;
		model.NumFaces = 7;

		Append(models, model);

		addLump(bsp::LumpIndex::Models, models);
	}

	{
		Bytes faces;

		bsp::Face face;
		face.PlaneNumber = 1;
		face.NumEdges = 4;

		if (options.IncludeGeometry)
		{
			// One hexagon face: FirstEdge 0, six surf edges, first texinfo entry.
			bsp::Face hexFace;
			hexFace.PlaneNumber = 0;
			hexFace.NumEdges = 6;
			hexFace.TexInfo = 0;
			Append(faces, hexFace);
		}
		else
		{
			Append(faces, face);
			Append(faces, face);
		}

		addLump(bsp::LumpIndex::Faces, faces);
	}

	{
		Bytes vertices;

		bsp::Vertex vertex;
		Append(vertices, vertex);

		if (options.IncludeGeometry)
		{
			// Hexagon in the XY plane; more than four points on purpose.
			const float points[6][3] = {
				{0.0f, 0.0f, 0.0f}, {64.0f, 0.0f, 0.0f}, {96.0f, 64.0f, 0.0f},
				{64.0f, 128.0f, 0.0f}, {0.0f, 128.0f, 0.0f}, {-32.0f, 64.0f, 0.0f}};

			for (const auto& point : points)
			{
				bsp::Vertex hexVertex;
				hexVertex.Point[0] = point[0];
				hexVertex.Point[1] = point[1];
				hexVertex.Point[2] = point[2];
				Append(vertices, hexVertex);
			}
		}

		addLump(bsp::LumpIndex::Vertexes, vertices);
	}

	if (options.IncludeGeometry)
	{
		Bytes edges;

		for (std::uint16_t i = 0; i < 6; ++i)
		{
			bsp::Edge edge;
			edge.Vertex[0] = static_cast<std::uint16_t>(1 + i);
			edge.Vertex[1] = static_cast<std::uint16_t>(1 + ((i + 1) % 6));
			Append(edges, edge);
		}

		addLump(bsp::LumpIndex::Edges, edges);

		Bytes surfEdges;

		for (std::int32_t i = 0; i < 6; ++i)
		{
			Append(surfEdges, i);
		}

		addLump(bsp::LumpIndex::SurfEdges, surfEdges);

		Bytes texInfos;

		bsp::TexInfo texInfo;
		texInfo.Vecs[0][0] = 1.0f;
		texInfo.Vecs[1][1] = 1.0f;
		texInfo.MipTexture = 0;
		texInfo.Flags = 0;
		Append(texInfos, texInfo);

		addLump(bsp::LumpIndex::TexInfo, texInfos);

		// 32 x 32 luxels worth of lighting so the lightmap layout stays in range.
		Bytes lighting(32 * 32 * 3, std::byte{0x40});
		addLump(bsp::LumpIndex::Lighting, lighting);
	}

	Bytes file;

	bsp::Header header;
	header.Version = options.Version;

	for (int i = 0; i < bsp::HeaderLumpCount; ++i)
	{
		header.Lumps[i] = lumps[static_cast<std::size_t>(i)];
	}

	Append(file, header);
	file.insert(file.end(), body.begin(), body.end());
	file.resize(file.size() + options.TrailingData, std::byte{0});

	return file;
}

bsp::BspFile Load(const std::filesystem::path& path)
{
	std::FILE* file = std::fopen(path.string().c_str(), "rb");

	assert(file);

	const auto data = bsp::LoadBspFile(path, file);

	std::fclose(file);

	return data;
}

bool HasWarning(const bsp::BspFile& data, std::string_view needle)
{
	return std::any_of(data.Warnings.begin(), data.Warnings.end(), [&](const std::string& warning)
		{
			return warning.find(needle) != std::string::npos;
		});
}

void TestEntitiesAndCounts()
{
	const auto path = TestDirectory / "valid30.bsp";
	WriteFile(path, BuildBsp({}));

	const auto data = Load(path);

	assert(data.Version == bsp::BspVersion::Goldsource);
	assert(!data.IsAlphaVersion());

	assert(data.Entities.size() == 2);
	assert(data.Entities[0].GetClassName() == "worldspawn");

	const auto* mapVersion = data.Entities[0].FindValue("mapversion");
	assert(mapVersion && *mapVersion == "220");

	assert(data.Entities[1].GetClassName() == "info_player_start");
	assert(data.FindFirstEntity("worldspawn") == &data.Entities[0]);
	assert(data.FindFirstEntity("func_door") == nullptr);

	assert(data.PlaneCount == 2);
	assert(data.VertexCount == 1);
	assert(data.FaceCount == 2);
	assert(data.TexInfoCount == 0);
	assert(data.Models.size() == 1);
	assert(data.Models[0].NumFaces == 7);
	assert(data.Models[0].VisLeafs == 42);

	assert(data.Textures.size() == 1);
	assert(data.Textures[0].Name == "test");
	assert(data.Textures[0].Width == 16);
	assert(data.Textures[0].Height == 16);
	assert(data.Textures[0].MipCount == 4);
	assert(data.Textures[0].HasData());
	assert(!data.Textures[0].IsMasked());
	assert(data.Textures[0].GetMipPixelCount(0) == 256);
	assert(data.Textures[0].GetMipPixelCount(3) == 4);

	assert(data.Warnings.empty());

	std::cout << "Version 30 header, entities, models and textures: OK\n";
}

void TestAlphaVersion()
{
	const auto path = TestDirectory / "alpha29.bsp";

	FixtureOptions options;
	options.Version = 29;

	WriteFile(path, BuildBsp(options));

	const auto data = Load(path);

	assert(data.Version == 29);
	assert(data.IsAlphaVersion());
	assert(HasWarning(data, "Alpha"));

	std::cout << "Version 29 alpha handling: OK\n";
}

void TestUnusedTextureSlot()
{
	const auto path = TestDirectory / "unused.bsp";

	FixtureOptions options;
	options.UnusedTextureSlot = true;

	WriteFile(path, BuildBsp(options));

	const auto data = Load(path);

	assert(data.Textures.size() == 2);
	assert(data.Textures[0].HasData());
	assert(!data.Textures[1].HasData());
	assert(data.Textures[1].LumpOffset == -1);

	std::cout << "Unused texture slots keep their index: OK\n";
}

void TestInvalidTextureDimensions()
{
	const auto path = TestDirectory / "baddims.bsp";

	FixtureOptions options;
	options.TextureWidth = 0;
	options.TextureHeight = 0;

	WriteFile(path, BuildBsp(options));

	const auto data = Load(path);

	assert(data.Textures.size() == 1);
	assert(HasWarning(data, "invalid dimensions"));

	std::cout << "Invalid texture dimensions are reported: OK\n";
}

void TestMaskedTexture()
{
	const auto path = TestDirectory / "masked.bsp";

	FixtureOptions options;
	options.TextureName = "{glass";

	WriteFile(path, BuildBsp(options));

	const auto data = Load(path);

	assert(data.Textures.size() == 1);
	assert(data.Textures[0].IsMasked());

	std::cout << "Masked texture detection: OK\n";
}

void TestLumpRemainderAndTrailingData()
{
	const auto path = TestDirectory / "remainder.bsp";

	FixtureOptions options;
	options.PlaneLumpExtraBytes = 6;
	options.TrailingData = 16;

	WriteFile(path, BuildBsp(options));

	const auto data = Load(path);

	assert(data.PlaneCount == 2);
	assert(HasWarning(data, "LUMP_PLANES"));
	assert(HasWarning(data, "after the last lump"));

	std::cout << "Lump remainder and trailing data warnings: OK\n";
}

void TestUnsupportedVersions()
{
	{
		const auto path = TestDirectory / "source.bsp";

		FixtureOptions options;
		options.Version = 46;

		WriteFile(path, BuildBsp(options));

		bool threw = false;

		try
		{
			static_cast<void>(Load(path));
		}
		catch (const AssetException& exception)
		{
			threw = true;

			assert(std::string{exception.what()}.find("unsupported BSP version 46") != std::string::npos);
		}

		assert(threw);
	}

	{
		const auto path = TestDirectory / "fastdl.bsp";

		FixtureOptions options;
		options.Version = static_cast<std::int32_t>(1329865020u);

		WriteFile(path, BuildBsp(options));

		bool threw = false;

		try
		{
			static_cast<void>(Load(path));
		}
		catch (const AssetException& exception)
		{
			threw = true;

			assert(std::string{exception.what()}.find("HTML/XML") != std::string::npos);
		}

		assert(threw);
	}

	{
		const auto path = TestDirectory / "truncated.bsp";
		WriteFile(path, Bytes(50, std::byte{0}));

		bool threw = false;

		try
		{
			static_cast<void>(Load(path));
		}
		catch (const AssetException& exception)
		{
			threw = true;

			assert(std::string{exception.what()}.find("too small") != std::string::npos);
		}

		assert(threw);
	}

	std::cout << "Unsupported, HTML and truncated files are rejected: OK\n";
}

void TestWorldBuilderKeepsAllPolygonVertices()
{
	const auto path = TestDirectory / "geometry30.bsp";

	FixtureOptions options;
	options.IncludeGeometry = true;
	WriteFile(path, BuildBsp(options));

	std::FILE* file = std::fopen(path.string().c_str(), "rb");
	assert(file);

	const auto data = bsp::LoadBspFileWithGeometry(path, file);
	std::fclose(file);

	const auto world = bsp::BuildWorld(data);

	assert(world.Opaque.size() == 1);
	assert(world.Opaque.front().Vertices.size() == 6);
}

void TestExternalTextureKeepsFaces()
{
	const auto path = TestDirectory / "external30.bsp";

	FixtureOptions options;
	options.IncludeGeometry = true;
	options.ExternalTexture = true;
	WriteFile(path, BuildBsp(options));

	std::FILE* file = std::fopen(path.string().c_str(), "rb");
	assert(file);

	const auto data = bsp::LoadBspFileWithGeometry(path, file);
	std::fclose(file);

	assert(data.Textures[0].External);
	assert(!data.Textures[0].HasData());

	const auto world = bsp::BuildWorld(data);

	assert(world.Opaque.size() == 1);
	assert(world.Textures.size() == 1);
	assert(world.Textures[0].Mip0.size() == static_cast<std::size_t>(world.Textures[0].Width) * world.Textures[0].Height);

	std::cout << "Faces with WAD textures are kept: OK\n";
}

void TestLumpOutOfBounds()
{
	auto bytes = BuildBsp({});

	auto header = bsp::Header{};
	std::memcpy(&header, bytes.data(), sizeof(header));

	header.Lumps[static_cast<std::size_t>(bsp::LumpIndex::Faces)].FileOffset = 0x7FFFFF00;
	header.Lumps[static_cast<std::size_t>(bsp::LumpIndex::Faces)].FileLength = 20;

	std::memcpy(bytes.data(), &header, sizeof(header));

	const auto path = TestDirectory / "oob.bsp";
	WriteFile(path, bytes);

	bool threw = false;

	try
	{
		static_cast<void>(Load(path));
	}
	catch (const AssetException& exception)
	{
		threw = true;

		assert(std::string{exception.what()}.find("LUMP_FACES") != std::string::npos);
	}

	assert(threw);

	std::cout << "Lumps outside the file are rejected: OK\n";
}

void TestEntityParsing()
{
	{
		std::vector<std::string> warnings;

		const auto entities = bsp::ParseEntities(
			"{\n\"classname\" \"worldspawn\"\n\"wad\" \"C:\\half-life\\valve\\halflife.wad\"\n}\n", warnings);

		assert(entities.size() == 1);
		assert(entities[0].KeyValues.size() == 2);
		assert(entities[0].GetClassName() == "worldspawn");

		const auto* wad = entities[0].FindValue("wad");
		assert(wad && *wad == "C:\\half-life\\valve\\halflife.wad");
		assert(warnings.empty());
	}

	{
		// Unterminated string and a key without value must not crash the parser.
		std::vector<std::string> warnings;

		const auto entities = bsp::ParseEntities("{\n\"classname\" \"worldspawn\"\n\"dangling\n", warnings);

		assert(entities.size() == 1);
		assert(!warnings.empty());
	}

	{
		std::vector<std::string> warnings;

		const auto entities = bsp::ParseEntities("", warnings);

		assert(entities.empty());
		assert(warnings.empty());
	}

	std::cout << "Entity parsing and malformed input: OK\n";
}

void TestIsBspFile()
{
	const auto validPath = TestDirectory / "valid30.bsp";

	std::FILE* file = std::fopen(validPath.string().c_str(), "rb");

	assert(file);
	assert(bsp::IsBspFile(file));

	// The helper must leave the stream usable.
	assert(std::fseek(file, 0, SEEK_SET) == 0);

	std::fclose(file);

	const auto invalidPath = TestDirectory / "fastdl.bsp";

	file = std::fopen(invalidPath.string().c_str(), "rb");

	assert(file);
	assert(!bsp::IsBspFile(file));

	std::fclose(file);

	std::cout << "IsBspFile signature check: OK\n";
}

void TestPackedMap()
{
	const auto plainPath = TestDirectory / "valid30.bsp";
	const auto packedPath = TestDirectory / "packed.bsp";

	Bytes plain(std::filesystem::file_size(plainPath));
	std::ifstream{plainPath, std::ios::binary}.read(reinterpret_cast<char*>(plain.data()),
		static_cast<std::streamsize>(plain.size()));

	Bytes packed;
	assert(pak::CompressLz4(plain, packed));
	std::ofstream{packedPath, std::ios::binary}.write(reinterpret_cast<const char*>(packed.data()),
		static_cast<std::streamsize>(packed.size()));

	std::FILE* file = std::fopen(packedPath.string().c_str(), "rb");
	assert(file && bsp::IsBspFile(file));
	const auto geometry = bsp::LoadBspFileWithGeometry(packedPath, file);
	std::fclose(file);

	const auto expected = Load(plainPath);
	const auto data = Load(packedPath);
	assert(data.Version == expected.Version && data.Entities.size() == expected.Entities.size());
	assert(data.Textures.size() == expected.Textures.size() && geometry.FaceCount == expected.FaceCount);

	// Damaged data has to be reported
	packed.back() ^= std::byte{0x5A};
	std::ofstream{packedPath, std::ios::binary}.write(reinterpret_cast<const char*>(packed.data()),
		static_cast<std::streamsize>(packed.size()));
	bool thrown = false;
	try
	{
		Load(packedPath);
	}
	catch (const AssetException&)
	{
		thrown = true;
	}
	assert(thrown);

	std::cout << "LZ4 packed map: OK\n";
}
}

int main()
{
	std::filesystem::remove_all(TestDirectory);
	std::filesystem::create_directories(TestDirectory);

	TestEntitiesAndCounts();
	TestAlphaVersion();
	TestUnusedTextureSlot();
	TestInvalidTextureDimensions();
	TestMaskedTexture();
	TestLumpRemainderAndTrailingData();
	TestUnsupportedVersions();
	TestLumpOutOfBounds();
	TestWorldBuilderKeepsAllPolygonVertices();
	TestExternalTextureKeepsFaces();
	TestEntityParsing();
	TestIsBspFile();
	TestPackedMap();

	std::filesystem::remove_all(TestDirectory);

	return 0;
}
