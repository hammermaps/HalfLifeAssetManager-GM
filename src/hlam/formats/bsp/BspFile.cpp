#include <algorithm>
#include <cstring>
#include <memory>

#include <fmt/format.h>

#include "application/AssetIO.hpp"
#include "formats/bsp/BspFile.hpp"
#include "formats/pak/Lz4Container.hpp"

namespace bsp
{
namespace
{
/**
*\t@brief First four bytes of an HTML error page ("<!--"). FastDL hosts answer a
*\tmissing BSP download with such a page, which then ends up on disk as a ".bsp".
*/
constexpr std::uint32_t BspIsXmlFileVersion = 1329865020u;

std::int64_t GetFileSize(FILE* file)
{
	if (std::fseek(file, 0, SEEK_END) != 0)
	{
		throw AssetException{"Could not determine the size of the BSP file"};
	}

	const auto size = std::ftell(file);

	std::rewind(file);

	if (size < 0)
	{
		throw AssetException{"Could not determine the size of the BSP file"};
	}

	return size;
}

bool HasRange(std::uint64_t offset, std::uint64_t length, std::uint64_t size)
{
	return offset <= size && length <= size - offset;
}

template<typename T>
bool ReadStruct(FILE* file, std::uint64_t offset, T& value)
{
	if (std::fseek(file, static_cast<long>(offset), SEEK_SET) != 0)
	{
		return false;
	}

	return std::fread(&value, sizeof(T), 1, file) == 1;
}

std::string ReadBytes(FILE* file, std::uint64_t offset, std::uint64_t length)
{
	std::string text(static_cast<std::size_t>(length), '\0');

	if (length == 0)
	{
		return text;
	}

	if (std::fseek(file, static_cast<long>(offset), SEEK_SET) != 0)
	{
		throw AssetException{"Could not seek in the BSP file"};
	}

	if (std::fread(text.data(), 1, static_cast<std::size_t>(length), file) != length)
	{
		throw AssetException{"Could not read from the BSP file"};
	}

	return text;
}

std::string ReadName(const char (&name)[LumpNameFieldLength])
{
	std::string result;

	for (char character : name)
	{
		if (character == '\0')
		{
			break;
		}

		result.push_back(character);
	}

	return result;
}

void AddRemainderWarning(BspFile& data, LumpIndex index, std::size_t structSize)
{
	const auto size = data.GetLumpSize(index);

	if (size % structSize != 0)
	{
		data.Warnings.push_back(fmt::format("{} lump length {} is not a multiple of {}, ignoring the remainder",
			GetLumpDisplayName(index), size, structSize));
	}
}

void LoadEntities(BspFile& data, FILE* file)
{
	const auto& lump = data.Lumps[static_cast<std::size_t>(LumpIndex::Entities)];

	if (lump.FileLength <= 0)
	{
		data.Warnings.push_back("The map has no entity lump");
		return;
	}

	data.EntityLumpSize = static_cast<std::size_t>(lump.FileLength);

	const auto text = ReadBytes(file, static_cast<std::uint64_t>(lump.FileOffset), data.EntityLumpSize);

	data.Entities = ParseEntities(text, data.Warnings);

	if (data.Entities.empty())
	{
		data.Warnings.push_back("The entity lump contains no entities");
	}
}

void LoadTextures(BspFile& data, FILE* file)
{
	const auto& lump = data.Lumps[static_cast<std::size_t>(LumpIndex::Textures)];

	if (lump.FileLength < static_cast<std::int32_t>(sizeof(MipTextureLump)))
	{
		data.Warnings.push_back("The map has no texture lump");
		return;
	}

	const auto lumpOffset = static_cast<std::uint64_t>(lump.FileOffset);
	const auto lumpLength = static_cast<std::uint64_t>(lump.FileLength);

	MipTextureLump header;

	if (!ReadStruct(file, lumpOffset, header))
	{
		throw AssetException{"Could not read the texture lump header"};
	}

	if (header.NumTextures < 0)
	{
		throw AssetException{fmt::format("The texture lump declares a negative texture count ({})",
			header.NumTextures)};
	}

	const auto maxEntries = (lumpLength - sizeof(MipTextureLump)) / sizeof(std::int32_t);

	std::int32_t textureCount = header.NumTextures;

	if (static_cast<std::uint64_t>(textureCount) > maxEntries)
	{
		data.Warnings.push_back(fmt::format(
			"The texture lump declares {} textures but only has room for {}, using {}",
			textureCount, maxEntries, maxEntries));
		textureCount = static_cast<std::int32_t>(maxEntries);
	}

	data.Textures.reserve(static_cast<std::size_t>(textureCount));

	for (std::int32_t i = 0; i < textureCount; ++i)
	{
		std::int32_t textureOffset = 0;

		if (!ReadStruct(file, lumpOffset + sizeof(MipTextureLump) + i * sizeof(std::int32_t), textureOffset))
		{
			throw AssetException{fmt::format("Could not read texture entry {}", i)};
		}

		Texture texture;

		texture.LumpOffset = textureOffset;

		// Negative offsets mark unused slots; they keep their index so texinfo stays valid.
		if (textureOffset < 0)
		{
			data.Textures.push_back(std::move(texture));
			continue;
		}

		const auto absoluteOffset = static_cast<std::uint64_t>(textureOffset);

		if (!HasRange(absoluteOffset, sizeof(MipTexture), lumpLength))
		{
			data.Warnings.push_back(fmt::format(
				"Texture {} has its header outside the texture lump (offset {}, lump size {})",
				i, textureOffset, lumpLength));

			data.Textures.push_back(std::move(texture));
			continue;
		}

		MipTexture mipTexture;

		if (!ReadStruct(file, lumpOffset + absoluteOffset, mipTexture))
		{
			throw AssetException{fmt::format("Could not read miptex {}", i)};
		}

		texture.Name = ReadName(mipTexture.Name);
		texture.Width = mipTexture.Width;
		texture.Height = mipTexture.Height;

		if (texture.Name.empty())
		{
			data.Warnings.push_back(fmt::format("Texture {} has an empty name", i));
		}

		if (texture.Width == 0 || texture.Height == 0
			|| texture.Width > MaxMapDimension || texture.Height > MaxMapDimension)
		{
			data.Warnings.push_back(fmt::format("Texture \"{}\" has invalid dimensions {}x{}",
				texture.Name, texture.Width, texture.Height));

			data.Textures.push_back(std::move(texture));
			continue;
		}

		texture.External = mipTexture.MipOffsets[0] == 0 && !texture.Name.empty();

		// Validate the mip chain: level 0 is mandatory, the others are optional.
		for (int level = 0; level < MipLevelCount; ++level)
		{
			if (mipTexture.MipOffsets[level] == 0)
			{
				break;
			}

			// Mip offsets are relative to the start of this miptex struct, not to the lump.
			const std::uint64_t levelOffset = absoluteOffset + static_cast<std::uint64_t>(mipTexture.MipOffsets[level]);

			const auto width = std::max<std::uint32_t>(1, texture.Width >> level);
			const auto height = std::max<std::uint32_t>(1, texture.Height >> level);
			const std::uint64_t levelSize = static_cast<std::uint64_t>(width) * height;

			if (!HasRange(levelOffset, levelSize, lumpLength))
			{
				data.Warnings.push_back(fmt::format(
					"Texture \"{}\" mip level {} is truncated ({}x{}, {} bytes at offset {})",
					texture.Name, level, width, height, levelSize, levelOffset));
				break;
			}

			++texture.MipCount;
		}

		// Embedded palette: uint16 entry count, then 256 RGB triples (GoldSrc convention).
		if (texture.MipCount > 0)
		{
			std::uint64_t chainEnd = mipTexture.MipOffsets[0];

			for (int level = 0; level < texture.MipCount; ++level)
			{
				chainEnd = std::max<std::uint64_t>(chainEnd, mipTexture.MipOffsets[level]
					+ static_cast<std::uint64_t>(texture.GetMipPixelCount(level)));
			}

			const std::uint64_t paletteOffset = absoluteOffset + chainEnd;

			if (HasRange(paletteOffset, 2 + 256 * 3, lumpLength))
			{
				std::uint16_t entryCount = 0;

				if (std::fseek(file, static_cast<long>(lumpOffset + paletteOffset), SEEK_SET) == 0
					&& std::fread(&entryCount, sizeof(entryCount), 1, file) == 1
					&& entryCount == 256)
				{
					std::array<std::uint8_t, 256 * 3> palette{};

					if (std::fread(palette.data(), 1, palette.size(), file) == palette.size())
					{
						for (std::size_t i = 0; i < texture.Palette.size(); ++i)
						{
							texture.Palette[i] = {palette[i * 3 + 0], palette[i * 3 + 1], palette[i * 3 + 2]};
						}

						texture.HasPalette = true;
					}
				}
			}
		}

		if (texture.MipCount == 0 && !texture.External)
		{
			data.Warnings.push_back(fmt::format(
				"Texture \"{}\" has no usable mip data", texture.Name));
		}

		data.Textures.push_back(std::move(texture));
	}
}

void LoadModels(BspFile& data, FILE* file)
{
	const auto& lump = data.Lumps[static_cast<std::size_t>(LumpIndex::Models)];

	if (lump.FileLength < static_cast<std::int32_t>(sizeof(Model)))
	{
		data.Warnings.push_back("The map has no model lump");
		return;
	}

	AddRemainderWarning(data, LumpIndex::Models, sizeof(Model));

	const auto modelCount = static_cast<std::uint32_t>(data.GetLumpSize(LumpIndex::Models) / sizeof(Model));

	if (modelCount > MaxMapModels)
	{
		data.Warnings.push_back(fmt::format("The map declares {} models, only the first {} are loaded",
			modelCount, MaxMapModels));
	}

	const auto count = std::min<std::uint32_t>(modelCount, MaxMapModels);

	data.Models.reserve(count);

	for (std::uint32_t i = 0; i < count; ++i)
	{
		Model model;

		if (!ReadStruct(file, static_cast<std::uint64_t>(lump.FileOffset) + i * sizeof(Model), model))
		{
			throw AssetException{fmt::format("Could not read model {}", i)};
		}

		ModelInfo info;

		std::memcpy(info.Mins, model.Mins, sizeof(info.Mins));
		std::memcpy(info.Maxs, model.Maxs, sizeof(info.Maxs));
		std::memcpy(info.Origin, model.Origin, sizeof(info.Origin));

		std::memcpy(info.HeadNodes, model.HeadNode, sizeof(info.HeadNodes));

		info.VisLeafs = model.VisLeafs;
		info.FirstFace = model.FirstFace;
		info.NumFaces = model.NumFaces;

		data.Models.push_back(info);
	}
}
}

namespace
{
/**
*\t@brief Reads a lump into a struct array.
*\tThe lump was already validated against the file size by LoadBspFile, so only the
*\tstruct-size remainder has to be handled here.
*/
template<typename T>
std::vector<T> ReadLumpArray(FILE* file, const Lump& lump, const char* lumpName)
{
	if (lump.FileLength < static_cast<std::int32_t>(sizeof(T)))
	{
		return {};
	}

	const auto count = static_cast<std::size_t>(lump.FileLength) / sizeof(T);

	std::vector<T> values(count);

	if (std::fseek(file, static_cast<long>(lump.FileOffset), SEEK_SET) != 0
		|| std::fread(values.data(), sizeof(T), count, file) != count)
	{
		throw AssetException{fmt::format("Could not read the {} lump", lumpName)};
	}

	return values;
}
}

const std::string* Entity::FindValue(std::string_view key) const
{
	for (const auto& [name, value] : KeyValues)
	{
		if (name.size() == key.size() && std::equal(name.begin(), name.end(), key.begin()))
		{
			return &value;
		}
	}

	return nullptr;
}

std::string_view Entity::GetClassName() const
{
	if (const auto* value = FindValue("classname"); value)
	{
		return *value;
	}

	return {};
}

std::uint32_t Texture::GetMipPixelCount(int level) const
{
	if (level < 0 || level >= MipCount)
	{
		return 0;
	}

	const auto width = std::max<std::uint32_t>(1, Width >> level);
	const auto height = std::max<std::uint32_t>(1, Height >> level);

	return width * height;
}

const Entity* BspFile::FindFirstEntity(std::string_view className) const
{
	for (const auto& entity : Entities)
	{
		if (entity.GetClassName() == className)
		{
			return &entity;
		}
	}

	return nullptr;
}

const char* GetLumpDisplayName(LumpIndex index)
{
	switch (index)
	{
	case LumpIndex::Entities: return "LUMP_ENTITIES";
	case LumpIndex::Planes: return "LUMP_PLANES";
	case LumpIndex::Textures: return "LUMP_TEXTURES";
	case LumpIndex::Vertexes: return "LUMP_VERTEXES";
	case LumpIndex::Visibility: return "LUMP_VISIBILITY";
	case LumpIndex::Nodes: return "LUMP_NODES";
	case LumpIndex::TexInfo: return "LUMP_TEXINFO";
	case LumpIndex::Faces: return "LUMP_FACES";
	case LumpIndex::Lighting: return "LUMP_LIGHTING";
	case LumpIndex::ClipNodes: return "LUMP_CLIPNODES";
	case LumpIndex::Leaves: return "LUMP_LEAVES";
	case LumpIndex::MarkSurfaces: return "LUMP_MARKSURFACES";
	case LumpIndex::Edges: return "LUMP_EDGES";
	case LumpIndex::SurfEdges: return "LUMP_SURFEDGES";
	case LumpIndex::Models: return "LUMP_MODELS";
	}

	return "LUMP_UNKNOWN";
}

bool UnpackBspFile(FILE* file, std::vector<std::byte>& data)
{
	char magic[4];
	std::rewind(file);
	const bool packed = std::fread(magic, 1, sizeof(magic), file) == sizeof(magic)
		&& pak::IsLz4Container(magic, sizeof(magic));
	std::rewind(file);

	if (!packed)
	{
		return false;
	}

	std::vector<std::byte> stored(static_cast<std::size_t>(GetFileSize(file)));
	std::rewind(file);
	const bool complete = std::fread(stored.data(), 1, stored.size(), file) == stored.size();
	std::rewind(file);

	std::string error{"Could not read the packed BSP file"};

	if (!complete || !pak::DecompressLz4(stored, data, &error))
	{
		throw AssetException{error};
	}

	return true;
}

namespace
{
using TemporaryFile = std::unique_ptr<FILE, decltype(&std::fclose)>;

/** @brief The unpacked contents of a packed map as a temporary file, null if the map is not packed. */
TemporaryFile OpenUnpacked(FILE* file)
{
	std::vector<std::byte> data;

	if (!UnpackBspFile(file, data))
	{
		return {nullptr, &std::fclose};
	}

	TemporaryFile result{std::tmpfile(), &std::fclose};

	if (!result || std::fwrite(data.data(), 1, data.size(), result.get()) != data.size())
	{
		throw AssetException{"Could not write the unpacked BSP file to a temporary file"};
	}

	std::rewind(result.get());
	return result;
}
}

bool IsBspFile(FILE* file)
{
	char magic[4];
	std::rewind(file);

	if (std::fread(magic, 1, sizeof(magic), file) == sizeof(magic) && pak::IsLz4Container(magic, sizeof(magic)))
	{
		std::rewind(file);
		return true;
	}

	Header header;

	if (!ReadStruct(file, 0, header))
	{
		std::rewind(file);
		return false;
	}

	std::rewind(file);

	return header.Version == BspVersion::Goldsource || header.Version == BspVersion::HalfLifeAlpha;
}

std::vector<Entity> ParseEntities(std::string_view text, std::vector<std::string>& warnings)
{
	std::vector<Entity> entities;

	Entity* current = nullptr;

	bool inQuotes = false;

	std::string token;
	std::string pendingKey;

	const auto flushToken = [&]()
	{
		if (token.empty())
		{
			return;
		}

		if (inQuotes)
		{
			return;
		}

		if (!current)
		{
			warnings.push_back("Found a key/value pair outside of an entity block");
			token.clear();
			return;
		}

		if (pendingKey.empty())
		{
			pendingKey = token;
		}
		else
		{
			current->KeyValues.emplace_back(std::move(pendingKey), token);
			pendingKey.clear();
		}

		token.clear();
	};

	for (const char character : text)
	{
		if (character == '"')
		{
			if (inQuotes)
			{
				inQuotes = false;

				if (!current)
				{
					warnings.push_back("Found a quoted string outside of an entity block");
				}
				else if (pendingKey.empty())
				{
					pendingKey = token;
				}
				else
				{
					current->KeyValues.emplace_back(std::move(pendingKey), token);
					pendingKey.clear();
				}

				token.clear();
			}
			else
			{
				inQuotes = true;
			}

			continue;
		}

		if (inQuotes)
		{
			token.push_back(character);
			continue;
		}

		switch (character)
		{
		case '{':
			if (current)
			{
				warnings.push_back("Found a nested entity block, closing the previous one");
			}

			entities.emplace_back();
			current = &entities.back();
			token.clear();
			pendingKey.clear();
			break;

		case '}':
			flushToken();

			if (!current)
			{
				warnings.push_back("Found an entity terminator without a block");
			}

			current = nullptr;
			inQuotes = false;
			break;

		case '\t':
		case '\n':
		case '\r':
		case ' ':
			flushToken();
			break;

		default:
			if (current)
			{
				token.push_back(character);
			}
			break;
		}
	}

	if (inQuotes)
	{
		warnings.push_back("The entity lump ends inside a quoted string");
	}

	if (!pendingKey.empty())
	{
		warnings.push_back(fmt::format("Entity key \"{}\" has no value", pendingKey));
	}

	return entities;
}

BspFile LoadBspFile(const std::filesystem::path& fileName, FILE* file)
{
	if (const auto unpacked = OpenUnpacked(file); unpacked)
	{
		return LoadBspFile(fileName, unpacked.get());
	}

	const auto fileSize = static_cast<std::uint64_t>(GetFileSize(file));

	if (fileSize < sizeof(Header))
	{
		throw AssetException{fmt::format("\"{}\" is too small to be a BSP file ({} bytes)",
			fileName.string(), fileSize)};
	}

	Header header;

	if (!ReadStruct(file, 0, header))
	{
		throw AssetException{fmt::format("Could not read the BSP header of \"{}\"", fileName.string())};
	}

	if (header.Version != BspVersion::Goldsource && header.Version != BspVersion::HalfLifeAlpha)
	{
		if (static_cast<std::uint32_t>(header.Version) == BspIsXmlFileVersion)
		{
			throw AssetException{fmt::format(
				"\"{}\" is not a BSP file: it starts with an HTML/XML page, usually a FastDL error page",
				fileName.string())};
		}

		throw AssetException{fmt::format(
			"\"{}\" has unsupported BSP version {}. Only GoldSrc (30) and Half-Life Alpha (29) are supported",
			fileName.string(), header.Version)};
	}

	BspFile data;

	data.Version = header.Version;

	std::uint64_t highestEnd = sizeof(Header);

	for (int i = 0; i < HeaderLumpCount; ++i)
	{
		const auto& lump = header.Lumps[i];

		data.Lumps[static_cast<std::size_t>(i)] = lump;

		if (lump.FileLength == 0)
		{
			continue;
		}

		const auto index = static_cast<LumpIndex>(i);

		if (lump.FileOffset < 0 || lump.FileLength < 0)
		{
			throw AssetException{fmt::format("{} has a negative offset or length (offset {}, length {})",
				GetLumpDisplayName(index), lump.FileOffset, lump.FileLength)};
		}

		if (!HasRange(static_cast<std::uint64_t>(lump.FileOffset),
			static_cast<std::uint64_t>(lump.FileLength), fileSize))
		{
			throw AssetException{fmt::format(
				"{} lies outside the file (offset {}, length {}, file size {})",
				GetLumpDisplayName(index), lump.FileOffset, lump.FileLength, fileSize)};
		}

		highestEnd = std::max(highestEnd,
			static_cast<std::uint64_t>(lump.FileOffset) + static_cast<std::uint64_t>(lump.FileLength));
	}

	if (highestEnd < fileSize)
	{
		data.Warnings.push_back(fmt::format("The file has {} bytes of data after the last lump",
			fileSize - highestEnd));
	}

	if (data.IsAlphaVersion())
	{
		data.Warnings.push_back(
			"This is a Half-Life Alpha (version 29) map. It is read as version 30, matching the decompiler");
	}

	AddRemainderWarning(data, LumpIndex::Planes, sizeof(Plane));
	AddRemainderWarning(data, LumpIndex::Vertexes, sizeof(Vertex));
	AddRemainderWarning(data, LumpIndex::Nodes, sizeof(Node));
	AddRemainderWarning(data, LumpIndex::TexInfo, sizeof(TexInfo));
	AddRemainderWarning(data, LumpIndex::Faces, sizeof(Face));
	AddRemainderWarning(data, LumpIndex::ClipNodes, sizeof(ClipNode));
	AddRemainderWarning(data, LumpIndex::Leaves, sizeof(Leaf));
	AddRemainderWarning(data, LumpIndex::Edges, sizeof(Edge));

	data.PlaneCount = static_cast<int>(data.GetLumpSize(LumpIndex::Planes) / sizeof(Plane));
	data.VertexCount = static_cast<int>(data.GetLumpSize(LumpIndex::Vertexes) / sizeof(Vertex));
	data.NodeCount = static_cast<int>(data.GetLumpSize(LumpIndex::Nodes) / sizeof(Node));
	data.TexInfoCount = static_cast<int>(data.GetLumpSize(LumpIndex::TexInfo) / sizeof(TexInfo));
	data.FaceCount = static_cast<int>(data.GetLumpSize(LumpIndex::Faces) / sizeof(Face));
	data.ClipNodeCount = static_cast<int>(data.GetLumpSize(LumpIndex::ClipNodes) / sizeof(ClipNode));
	data.LeafCount = static_cast<int>(data.GetLumpSize(LumpIndex::Leaves) / sizeof(Leaf));
	data.MarkSurfaceCount = static_cast<int>(data.GetLumpSize(LumpIndex::MarkSurfaces) / sizeof(std::uint16_t));
	data.EdgeCount = static_cast<int>(data.GetLumpSize(LumpIndex::Edges) / sizeof(Edge));
	data.SurfEdgeCount = static_cast<int>(data.GetLumpSize(LumpIndex::SurfEdges) / sizeof(std::int32_t));

	LoadEntities(data, file);
	LoadTextures(data, file);
	LoadModels(data, file);

	std::rewind(file);

	return data;
}

BspFile LoadBspFileWithGeometry(const std::filesystem::path& fileName, FILE* file)
{
	if (const auto unpacked = OpenUnpacked(file); unpacked)
	{
		return LoadBspFileWithGeometry(fileName, unpacked.get());
	}

	auto data = LoadBspFile(fileName, file);

	data.Planes = ReadLumpArray<Plane>(file, data.Lumps[static_cast<std::size_t>(LumpIndex::Planes)], "LUMP_PLANES");
	data.Vertices = ReadLumpArray<Vertex>(file, data.Lumps[static_cast<std::size_t>(LumpIndex::Vertexes)],
		"LUMP_VERTEXES");
	data.Edges = ReadLumpArray<Edge>(file, data.Lumps[static_cast<std::size_t>(LumpIndex::Edges)], "LUMP_EDGES");
	data.SurfEdges = ReadLumpArray<std::int32_t>(file,
		data.Lumps[static_cast<std::size_t>(LumpIndex::SurfEdges)], "LUMP_SURFEDGES");
	data.Faces = ReadLumpArray<Face>(file, data.Lumps[static_cast<std::size_t>(LumpIndex::Faces)], "LUMP_FACES");
	data.TexInfos = ReadLumpArray<TexInfo>(file,
		data.Lumps[static_cast<std::size_t>(LumpIndex::TexInfo)], "LUMP_TEXINFO");
	data.Nodes = ReadLumpArray<Node>(file, data.Lumps[static_cast<std::size_t>(LumpIndex::Nodes)], "LUMP_NODES");
	data.Leaves = ReadLumpArray<Leaf>(file, data.Lumps[static_cast<std::size_t>(LumpIndex::Leaves)], "LUMP_LEAVES");
	data.ClipNodes = ReadLumpArray<ClipNode>(file,
		data.Lumps[static_cast<std::size_t>(LumpIndex::ClipNodes)], "LUMP_CLIPNODES");
	data.MarkSurfaces = ReadLumpArray<std::uint16_t>(file,
		data.Lumps[static_cast<std::size_t>(LumpIndex::MarkSurfaces)], "LUMP_MARKSURFACES");

	{
		const auto& lump = data.Lumps[static_cast<std::size_t>(LumpIndex::Lighting)];

		if (lump.FileLength > 0)
		{
			data.Lighting.resize(static_cast<std::size_t>(lump.FileLength));

			if (std::fseek(file, static_cast<long>(lump.FileOffset), SEEK_SET) != 0
				|| std::fread(data.Lighting.data(), 1, data.Lighting.size(), file) != data.Lighting.size())
			{
				throw AssetException{"Could not read the LUMP_LIGHTING data"};
			}
		}
	}

	// Texture pixels: the renderer needs mip level 0 for every usable miptex.
	{
		const auto& lump = data.Lumps[static_cast<std::size_t>(LumpIndex::Textures)];

		for (auto& texture : data.Textures)
		{
			if (!texture.HasData())
			{
				continue;
			}

			const auto pixelCount = static_cast<std::size_t>(texture.Width) * static_cast<std::size_t>(texture.Height);

			if (pixelCount == 0)
			{
				continue;
			}

			texture.Mip0.resize(pixelCount);

			const auto offset = static_cast<std::uint64_t>(lump.FileOffset)
				+ static_cast<std::uint64_t>(texture.LumpOffset) + sizeof(MipTexture);

			if (offset + pixelCount > static_cast<std::uint64_t>(lump.FileOffset + lump.FileLength))
			{
				continue;
			}

			if (std::fseek(file, static_cast<long>(offset), SEEK_SET) == 0)
			{
				if (std::fread(texture.Mip0.data(), 1, pixelCount, file) != pixelCount)
				{
					texture.Mip0.clear();
				}
			}
		}
	}

	data.Warnings.push_back(fmt::format("Loaded geometry: {} planes, {} vertices, {} faces, {} lighting bytes",
		data.Planes.size(), data.Vertices.size(), data.Faces.size(), data.Lighting.size()));

	std::rewind(file);

	return data;
}
}
