/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*
*	This product contains software technology licensed from Id
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc.
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/

#pragma once

#include <cstddef>
#include <cstdint>

/**
*\t@file
*
*\tOn-disk structures for GoldSrc BSP files, taken from the Half-Life SDK `bspfile.h`.
*\tNothing here is written by HLAM: BSP files are opened read-only and the format
*\tstructures must stay byte compatible with the engine and the compiler.
*/

namespace bsp
{
namespace BspVersion
{
inline constexpr std::int32_t HalfLifeAlpha{29};
inline constexpr std::int32_t Goldsource{30};
}

inline constexpr int HeaderLumpCount = 15;

inline constexpr std::size_t LumpNameFieldLength = 16;

inline constexpr std::uint32_t MaxMapDimension = 4096;

inline constexpr std::uint32_t MaxMapModels = 1024;

inline constexpr std::uint32_t MaxMapPlanes = 65536;

inline constexpr std::uint32_t MaxMapTextures = 2048;

inline constexpr std::uint32_t MaxMapTexInfo = 32768;

inline constexpr std::uint32_t MaxMapFaces = 65536;

inline constexpr std::uint32_t MaxMapClipNodes = 32768;

inline constexpr std::uint32_t MaxMapLeaves = 8192;

inline constexpr std::uint32_t MaxMapNodes = 32768;

inline constexpr std::uint32_t MaxMapSurfEdges = 512000;

inline constexpr std::uint32_t MaxMapMarkSurfaces = 65536;

inline constexpr std::uint32_t MaxMapBrushes = 4096;

inline constexpr std::uint32_t MaxMapBrushSides = 65536;

inline constexpr std::uint32_t MaxMapMipTextures = 2048;

inline constexpr int MipLevelCount = 4;

/**
*\t@brief Order of the lumps in the header. Same order as the engine's `LUMP_*` enum.
*/
enum class LumpIndex
{
	Entities = 0,
	Planes,
	Textures,
	Vertexes,
	Visibility,
	Nodes,
	TexInfo,
	Faces,
	Lighting,
	ClipNodes,
	Leaves,
	MarkSurfaces,
	Edges,
	SurfEdges,
	Models,
};

/**
*\t@brief One lump directory entry.
*/
struct Lump
{
	std::int32_t FileOffset = 0;
	std::int32_t FileLength = 0;
};

/**
*\t@brief File header: version followed by the lump directory.
*/
struct Header
{
	std::int32_t Version = 0;
	Lump Lumps[HeaderLumpCount];
};

static_assert(sizeof(Lump) == 8);
static_assert(sizeof(Header) == 4 + HeaderLumpCount * sizeof(Lump));

/**
*\t@brief A model entry, the world is model 0.
*/
struct Model
{
	float Mins[3]{};
	float Maxs[3]{};
	float Origin[3]{};
	std::int32_t HeadNode[4]{};
	std::int32_t VisLeafs = 0;
	std::int32_t FirstFace = 0;
	std::int32_t NumFaces = 0;
};

static_assert(sizeof(Model) == 64);

/**
*\t@brief A miptex texture header.
*\tNegative @ref MipOffsets mean "texture not used, keep the name".
*/
struct MipTexture
{
	char Name[LumpNameFieldLength]{};
	std::uint32_t Width = 0;
	std::uint32_t Height = 0;
	std::uint32_t MipOffsets[MipLevelCount]{};
};

static_assert(sizeof(MipTexture) == 40);

/**
*\t@brief Start of the texture lump: texture count followed by per-texture offsets,
*\twhere -1 means the texture has no data.
*/
struct MipTextureLump
{
	std::int32_t NumTextures = 0;
};

struct Plane
{
	float Normal[3]{};
	float Dist = 0;
	std::int32_t Type = 0;
};

struct Node
{
	std::int32_t PlaneNumber = 0;
	std::int16_t Children[2]{};
	std::int16_t Mins[3]{};
	std::int16_t Maxs[3]{};
	std::uint16_t FirstFace = 0;
	std::uint16_t NumFaces = 0;
};

struct Leaf
{
	std::int32_t Contents = 0;
	std::int32_t VisOffset = 0;
	std::int16_t Mins[3]{};
	std::int16_t Maxs[3]{};
	std::uint16_t FirstMarkSurface = 0;
	std::uint16_t NumMarkSurfaces = 0;
	std::uint8_t AmbientLevel[4]{};
};

struct ClipNode
{
	std::int32_t PlaneNumber = 0;
	std::int16_t Children[2]{};
};

struct Face
{
	std::uint16_t PlaneNumber = 0;
	std::int16_t Side = 0;
	std::int32_t FirstEdge = 0;
	std::int16_t NumEdges = 0;
	std::int16_t TexInfo = 0;
	std::uint8_t Styles[4]{};
	std::int32_t LightOffset = 0;
};

struct Edge
{
	std::uint16_t Vertex[2]{};
};

struct TexInfo
{
	float Vecs[2][4]{};
	std::int32_t MipTexture = 0;
	std::int32_t Flags = 0;
};

struct Vertex
{
	float Point[3]{};
};
}
