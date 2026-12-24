#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/bsp/BspFileFormat.hpp"
#include "graphics/Palette.hpp"

/**
*\t@brief Read-only access to GoldSrc BSP files (version 29 alpha and 30).
*\tDeliberately free of Qt and of any decompiler logic: this is a format reader, the
*\tmap decompiler stays a separate GPL-2.0-only program (see tools/mapdecompiler).
*/
namespace bsp
{
/**
*\t@brief One map entity: an ordered list of key/value pairs.
*/
struct Entity
{
	std::vector<std::pair<std::string, std::string>> KeyValues;

	/**
	*\t@brief Returns the value of the first pair with the given key, or nullptr.
	*/
	const std::string* FindValue(std::string_view key) const;

	std::string_view GetClassName() const;
};

/**
*\t@brief One miptex entry of the texture lump. Entries with a negative offset have no data
*\tbut still occupy an index, so they are kept to keep texinfo indices aligned.
*/
struct Texture
{
	std::string Name;
	std::uint32_t Width = 0;
	std::uint32_t Height = 0;
	/** @brief Number of mip levels stored in the file (0 for unused entries). */
	int MipCount = 0;
	/** @brief Offset of this texture inside the texture lump, negative if unused. */
	std::int32_t LumpOffset = -1;

	/** @brief Mip level 0 as palette indices, filled by @ref LoadBspFileWithGeometry. */
	std::vector<std::byte> Mip0;

	/**
	*\t@brief Palette embedded after the mip chain of this miptex.
	*\tGoldSrc writes a uint16 entry count followed by 256 RGB triples, so every world
	*\ttexture carries the palette its indices refer to.
	*/
	graphics::RGBPalette Palette;

	/** @brief Whether the embedded palette could be read. */
	bool HasPalette = false;

	/** @brief The map only stores name and size, the pixels are in a WAD. */
	bool External = false;

	/** @brief WAD the pixels were taken from, empty until they are resolved. */
	std::string ExternalSource;

	bool HasData() const { return LumpOffset >= 0 && MipCount > 0; }

	/** @brief Whether faces can use this slot, with or without pixels. */
	bool IsUsed() const { return HasData() || External; }

	bool IsMasked() const { return !Name.empty() && Name.front() == '{'; }

	std::uint32_t GetMipPixelCount(int level) const;
};

struct ModelInfo
{
	float Mins[3]{};
	float Maxs[3]{};
	float Origin[3]{};
	std::int32_t HeadNodes[4]{};
	std::int32_t VisLeafs = 0;
	std::int32_t FirstFace = 0;
	std::int32_t NumFaces = 0;
};

/**
*\t@brief Everything HLAM reads from a BSP file for display purposes.
*\tGeometry itself is not decoded: brush reconstruction is the decompiler's job.
*/
struct BspFile
{
	std::int32_t Version = 0;

	std::array<Lump, HeaderLumpCount> Lumps{};

	std::vector<Entity> Entities;

	std::vector<Texture> Textures;

	std::vector<ModelInfo> Models;

	int PlaneCount = 0;
	int VertexCount = 0;
	int NodeCount = 0;
	int TexInfoCount = 0;
	int FaceCount = 0;
	int ClipNodeCount = 0;
	int LeafCount = 0;
	int MarkSurfaceCount = 0;
	int EdgeCount = 0;
	int SurfEdgeCount = 0;

	// Geometry arrays. Loaded on request (WorldBuildOptions::LoadGeometry) because the
	// overview does not need them and large maps carry several megabytes of data.
	std::vector<Plane> Planes;
	std::vector<Vertex> Vertices;
	std::vector<Edge> Edges;
	std::vector<std::int32_t> SurfEdges;
	std::vector<Face> Faces;
	std::vector<TexInfo> TexInfos;
	std::vector<Node> Nodes;
	std::vector<Leaf> Leaves;
	std::vector<ClipNode> ClipNodes;
	std::vector<std::uint16_t> MarkSurfaces;
	/** @brief Lighting lump as RGB lightmaps, indexed through Face::LightOffset. */
	std::vector<std::byte> Lighting;

	/** @brief Parsed entity lump size in bytes, useful for the overview. */
	std::size_t EntityLumpSize = 0;

	/** @brief Non-fatal problems found while loading. */
	std::vector<std::string> Warnings;

	bool IsAlphaVersion() const { return Version == BspVersion::HalfLifeAlpha; }

	bool HasEntities() const { return !Entities.empty(); }

	std::size_t GetLumpSize(LumpIndex index) const
	{
		const auto& lump = Lumps[static_cast<std::size_t>(index)];

		return lump.FileLength > 0 ? static_cast<std::size_t>(lump.FileLength) : 0;
	}

	/**
	*\t@brief Returns the entity with the given class name, or nullptr.
	*/
	const Entity* FindFirstEntity(std::string_view className) const;
};

/**
*\t@brief Checks the version signature without loading anything else.
*/
bool IsBspFile(FILE* file);

/**
*	@brief Unpacks a PrimeXT map that is stored in an LZ4 container.
*	@return false if the file is not packed; throws AssetException if the container is damaged.
*/
bool UnpackBspFile(FILE* file, std::vector<std::byte>& data);

/**
*\t@brief Parses a BSP file.
*\t@param fileName Used for error messages only.
*\t@param file Open file positioned anywhere; the function reads from the start.
*\t@throws AssetException if the version is unsupported or a lump is out of bounds.
*/
BspFile LoadBspFile(const std::filesystem::path& fileName, FILE* file);

/**
*\t@brief Loads a BSP file and additionally reads the geometry arrays the world renderer needs.
*\tSame validation rules as @ref LoadBspFile; unusable lumps are dropped with a warning so a
*\tpartially damaged map can still be inspected.
*/
BspFile LoadBspFileWithGeometry(const std::filesystem::path& fileName, FILE* file);

/**
*\t@brief Parses the entity lump text into entities.
*\tMalformed input ends the parse and is reported through @p warnings.
*/
std::vector<Entity> ParseEntities(std::string_view text, std::vector<std::string>& warnings);

/**
*\t@brief Human readable lump name, e.g. "LUMP_ENTITIES".
*/
const char* GetLumpDisplayName(LumpIndex index);
}
