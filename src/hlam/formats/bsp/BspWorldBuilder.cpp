#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include <glm/geometric.hpp>
#include <cstring>
#include <unordered_map>

#include <fmt/format.h>

#include "formats/bsp/BspWorldBuilder.hpp"

namespace bsp
{
namespace
{
/** @brief Lightmaps are packed into an atlas of this width, like the original tools do. */
constexpr int LightmapPageWidth = 1024;
constexpr int LightmapBlockSize = 16;

struct FaceGeometry
{
	/** @brief Polygon points in winding order; faces can have more than four vertices. */
	std::vector<glm::vec3> Points;
	int Count = 0;
	bool Valid = false;
};

glm::vec3 ReadPoint(const float* values)
{
	return {values[0], values[1], values[2]};
}

/**
*\t@brief Builds the polygon of a face from its surface edges.
*/
FaceGeometry GetFaceGeometry(const BspFile& file, const Face& face)
{
	FaceGeometry geometry{};

	if (face.NumEdges < 3)
	{
		return geometry;
	}

	const auto firstEdge = static_cast<std::size_t>(face.FirstEdge);

	if (firstEdge + static_cast<std::size_t>(face.NumEdges) > file.SurfEdges.size())
	{
		return geometry;
	}

	geometry.Points.reserve(static_cast<std::size_t>(face.NumEdges));

	for (int i = 0; i < face.NumEdges; ++i)
	{
		const std::int32_t surfEdge = file.SurfEdges[firstEdge + static_cast<std::size_t>(i)];

		const auto edgeIndex = static_cast<std::size_t>(surfEdge < 0 ? -surfEdge : surfEdge);

		if (edgeIndex >= file.Edges.size())
		{
			return {};
		}

		const auto vertexIndex = static_cast<std::size_t>(
			surfEdge >= 0 ? file.Edges[edgeIndex].Vertex[0] : file.Edges[edgeIndex].Vertex[1]);

		if (vertexIndex >= file.Vertices.size())
		{
			return {};
		}

		geometry.Points.push_back(ReadPoint(file.Vertices[vertexIndex].Point));
		++geometry.Count;
	}

	geometry.Valid = geometry.Count >= 3;

	return geometry;
}

/**
*	@brief Grey checkerboard for textures whose WAD is not available, so the geometry stays visible.
*/
void SetPlaceholder(WorldTexture& texture)
{
	constexpr int cellSize = 16;

	texture.Palette[0] = {96, 96, 96};
	texture.Palette[1] = {128, 128, 128};
	texture.HasPalette = true;
	texture.Masked = false;
	texture.Mip0.resize(static_cast<std::size_t>(texture.Width) * static_cast<std::size_t>(texture.Height));

	for (int y = 0; y < texture.Height; ++y)
	{
		for (int x = 0; x < texture.Width; ++x)
		{
			texture.Mip0[static_cast<std::size_t>(y) * static_cast<std::size_t>(texture.Width)
				+ static_cast<std::size_t>(x)] = static_cast<std::byte>((x / cellSize + y / cellSize) & 1);
		}
	}
}

struct LightmapLayout
{
	int Width = 0;
	int Height = 0;
	int X = 0;
	int Y = 0;
	int BlockMinS = 0;
	int BlockMinT = 0;
	bool Valid = false;
};

/**
*\t@brief Computes the lightmap extent and atlas position of a face (Quake/GoldSrc rules).
*/
LightmapLayout LayoutLightmap(const BspFile& file, const Face& face, const TexInfo& texInfo,
	const FaceGeometry& geometry, int& cursorX, int& cursorY, int& rowHeight)
{
	LightmapLayout layout{};

	if (face.LightOffset < 0 || file.Lighting.empty())
	{
		return layout;
	}

	float minS = 1e30f, minT = 1e30f, maxS = -1e30f, maxT = -1e30f;

	for (int i = 0; i < geometry.Count; ++i)
	{
		const auto& point = geometry.Points[static_cast<std::size_t>(i)];

		const float s = point.x * texInfo.Vecs[0][0] + point.y * texInfo.Vecs[0][1]
			+ point.z * texInfo.Vecs[0][2] + texInfo.Vecs[0][3];

		const float t = point.x * texInfo.Vecs[1][0] + point.y * texInfo.Vecs[1][1]
			+ point.z * texInfo.Vecs[1][2] + texInfo.Vecs[1][3];

		minS = std::min(minS, s);
		maxS = std::max(maxS, s);
		minT = std::min(minT, t);
		maxT = std::max(maxT, t);
	}

	const int blockMinS = static_cast<int>(std::floor(minS / LightmapBlockSize));
	const int blockMinT = static_cast<int>(std::floor(minT / LightmapBlockSize));
	const int blockMaxS = static_cast<int>(std::ceil(maxS / LightmapBlockSize));
	const int blockMaxT = static_cast<int>(std::ceil(maxT / LightmapBlockSize));

	layout.Width = blockMaxS - blockMinS + 1;
	layout.Height = blockMaxT - blockMinT + 1;

	layout.BlockMinS = blockMinS;
	layout.BlockMinT = blockMinT;

	if (layout.Width <= 0 || layout.Height <= 0 || layout.Width > 17 || layout.Height > 17)
	{
		return layout;
	}

	const auto pixelCount = static_cast<std::size_t>(layout.Width) * static_cast<std::size_t>(layout.Height);

	if (static_cast<std::size_t>(face.LightOffset) + pixelCount * 3 > file.Lighting.size())
	{
		return layout;
	}

	if (cursorX + layout.Width > LightmapPageWidth)
	{
		cursorX = 0;
		cursorY += rowHeight;
		rowHeight = 0;
	}

	layout.X = cursorX;
	layout.Y = cursorY;

	cursorX += layout.Width;
	rowHeight = std::max(rowHeight, layout.Height);

	layout.Valid = true;

	return layout;
}

void CopyLightmap(const BspFile& file, const Face& face, const LightmapLayout& layout, std::vector<std::byte>& rgba,
	int pageWidth)
{
	const auto* source = reinterpret_cast<const std::uint8_t*>(file.Lighting.data()) + face.LightOffset;

	for (int y = 0; y < layout.Height; ++y)
	{
		for (int x = 0; x < layout.Width; ++x)
		{
			const auto sourceIndex = static_cast<std::size_t>(y * layout.Width + x) * 3;

			const auto targetIndex = (static_cast<std::size_t>(layout.Y + y) * static_cast<std::size_t>(pageWidth)
				+ static_cast<std::size_t>(layout.X + x)) * 4;

			rgba[targetIndex + 0] = static_cast<std::byte>(source[sourceIndex + 0]);
			rgba[targetIndex + 1] = static_cast<std::byte>(source[sourceIndex + 1]);
			rgba[targetIndex + 2] = static_cast<std::byte>(source[sourceIndex + 2]);
			rgba[targetIndex + 3] = std::byte{255};
		}
	}
}

const std::string* FindValue(const Entity& entity, std::string_view key)
{
	return entity.FindValue(key);
}

bool ParseVector(const std::string* value, glm::vec3& result)
{
	if (!value)
	{
		return false;
	}

	return std::sscanf(value->c_str(), "%f %f %f", &result.x, &result.y, &result.z) == 3;
}

bool ParseAngles(const std::string* value, float& pitch, float& yaw)
{
	if (!value)
	{
		return false;
	}

	float roll = 0;

	const auto parsed = std::sscanf(value->c_str(), "%f %f %f", &pitch, &yaw, &roll);

	if (parsed < 2)
	{
		return false;
	}

	return true;
}
}

bool IsSkyTextureName(std::string_view name)
{
	return name == "sky" || name.rfind("sky", 0) == 0;
}

/**
*\t@brief Default studio model of an entity class.
*\tRetail maps usually leave the "model" key out for monsters, the engine assigns it from the
*\tclass, so the viewer needs the same table to list and mark them.
*/
std::string_view GetDefaultModelForClass(std::string_view className)
{
	struct Entry
	{
		std::string_view ClassName;
		std::string_view Model;
	};

	static constexpr Entry entries[] = {
		{"monster_alien_grunt", "models/agrunt.mdl"},
		{"monster_alien_slave", "models/islave.mdl"},
		{"monster_apache", "models/apache.mdl"},
		{"monster_babycrab", "models/baby_headcrab.mdl"},
		{"monster_barnacle", "models/barnacle.mdl"},
		{"monster_barney", "models/barney.mdl"},
		{"monster_barney_dead", "models/barney.mdl"},
		{"monster_bullchicken", "models/bullsquid.mdl"},
		{"monster_cockroach", "models/roach.mdl"},
		{"monster_gargantua", "models/garg.mdl"},
		{"monster_headcrab", "models/headcrab.mdl"},
		{"monster_houndeye", "models/houndeye.mdl"},
		{"monster_human_assassin", "models/hassassin.mdl"},
		{"monster_human_grunt", "models/hgrunt.mdl"},
		{"monster_human_grunt_ally", "models/hgrunt.mdl"},
		{"monster_hwgrunt", "models/hwgrunt.mdl"},
		{"monster_ichthyosaur", "models/ichthyosaur.mdl"},
		{"monster_leech", "models/leech.mdl"},
		{"monster_miniturret", "models/miniturret.mdl"},
		{"monster_nihilanth", "models/nihilanth.mdl"},
		{"monster_osprey", "models/osprey.mdl"},
		{"monster_scientist", "models/scientist.mdl"},
		{"monster_scientist_dead", "models/scientist.mdl"},
		{"monster_sentry", "models/sentry.mdl"},
		{"monster_sitting_scientist", "models/scientist.mdl"},
		{"monster_snark", "models/snark.mdl"},
		{"monster_turret", "models/turret.mdl"},
		{"monster_zombie", "models/zombie.mdl"},
		{"monster_zombie_barney", "models/zombie.mdl"},
		{"monster_zombie_soldier", "models/zombie.mdl"},
	};

	for (const auto& entry : entries)
	{
		if (entry.ClassName == className)
		{
			return entry.Model;
		}
	}

	return {};
}

/** @brief Categorizes an entity by its classname. */
MarkerKind ClassifyMarker(std::string_view className)
{
	if (className.rfind("monster_", 0) == 0) { return MarkerKind::Monster; }
	if (className.rfind("item_", 0) == 0) { return MarkerKind::Item; }
	if (className.rfind("weapon_", 0) == 0) { return MarkerKind::Weapon; }
	if (className.rfind("ammo_", 0) == 0) { return MarkerKind::Weapon; }
	if (className.rfind("trigger_", 0) == 0) { return MarkerKind::Trigger; }
	if (className.rfind("func_", 0) == 0) { return MarkerKind::Func; }
	if (className.rfind("light", 0) == 0) { return MarkerKind::Light; }
	if (className.rfind("info_player", 0) == 0) { return MarkerKind::PlayerStart; }
	if (className.rfind("env_", 0) == 0 || className.rfind("ambient_", 0) == 0) { return MarkerKind::Environment; }
	if (className.rfind("sound", 0) == 0 || className.rfind("speaker", 0) == 0) { return MarkerKind::Sound; }
	if (className.rfind("path_", 0) == 0 || className == "info_node" || className.rfind("node_", 0) == 0)
	{
		return MarkerKind::Path;
	}

	return MarkerKind::Unknown;
}

bool IsToolTexture(std::string_view name)
{
	// Textures the engine never draws: brush is a volume, not a surface.
	static constexpr std::string_view toolTextures[] = {
		"aaatrigger", "origin", "clip", "null", "bevel", "hint", "skip", "solidhint", "aaatrigger1"};

	for (const auto toolTexture : toolTextures)
	{
		if (name == toolTexture)
		{
			return true;
		}
	}

	return false;
}

bool IsWaterTextureName(std::string_view name)
{
	// GoldSrc liquid textures are named !water1, !slime, !lava, !fall, ...
	return !name.empty() && name.front() == '!';
}

std::string GetTextureLookupName(std::string_view name)
{
	// Animated textures are "+0name", "+aname", ...; the WAD stores the name without prefix.
	if (name.size() > 2 && name.front() == '+' && !std::isalpha(static_cast<unsigned char>(name[1])))
	{
		return std::string{name.substr(2)};
	}

	return std::string{name};
}

BspWorld BuildWorld(const BspFile& file, const WorldBuildOptions& options)
{
	BspWorld world{};

	if (file.Vertices.empty() || file.Faces.empty() || file.TexInfos.empty() || file.Edges.empty())
	{
		world.Warnings.push_back("The map has no face geometry to draw");
		return world;
	}

	// 1) Textures: name lookup plus the pixel data the renderer uploads later.
	world.Textures.reserve(file.Textures.size());

	std::vector<std::size_t> textureIndexByLump;

	textureIndexByLump.reserve(file.Textures.size());

	for (const auto& texture : file.Textures)
	{
		if (!texture.IsUsed())
		{
			textureIndexByLump.push_back(static_cast<std::size_t>(-1));
			continue;
		}

		const auto lookupName = GetTextureLookupName(texture.Name);

		if (lookupName.empty())
		{
			textureIndexByLump.push_back(static_cast<std::size_t>(-1));
			continue;
		}

		textureIndexByLump.push_back(world.Textures.size());

		WorldTexture entry;

		entry.Name = lookupName;
		entry.Width = static_cast<int>(texture.Width);
		entry.Height = static_cast<int>(texture.Height);
		entry.Masked = texture.IsMasked();
		entry.Palette = texture.Palette;
		entry.HasPalette = texture.HasPalette;

		const auto pixelCount = static_cast<std::size_t>(texture.Width) * static_cast<std::size_t>(texture.Height);

		if (texture.Mip0.size() == pixelCount)
		{
			entry.Mip0 = texture.Mip0;
		}
		else
		{
			SetPlaceholder(entry);
		}

		if (!texture.Mip0.empty() && texture.Mip0.size() != pixelCount)
		{
			world.Warnings.push_back(fmt::format("Texture \"{}\" has a short mip chain", lookupName));
		}

		world.Textures.push_back(std::move(entry));
	}

	// 2) Lightmap atlas: first pass computes the layout, second copies the pixels.
	int cursorX = 0;
	int cursorY = 0;
	int rowHeight = 0;

	struct FacePlan
	{
		std::size_t FaceIndex;
		LightmapLayout Layout;
	};

	std::vector<FacePlan> lightmapPlans;

	lightmapPlans.reserve(file.Faces.size());

	for (std::size_t faceIndex = 0; faceIndex < file.Faces.size(); ++faceIndex)
	{
		const auto& face = file.Faces[faceIndex];

		if (face.TexInfo < 0 || static_cast<std::size_t>(face.TexInfo) >= file.TexInfos.size())
		{
			continue;
		}

		if (!options.BuildLightmaps)
		{
			continue;
		}

		const auto geometry = GetFaceGeometry(file, face);

		if (!geometry.Valid)
		{
			continue;
		}

		auto layout = LayoutLightmap(file, face, file.TexInfos[static_cast<std::size_t>(face.TexInfo)],
			geometry, cursorX, cursorY, rowHeight);

		if (layout.Valid)
		{
			lightmapPlans.push_back({faceIndex, layout});
		}
	}

	const int pageHeight = std::max(1, cursorY + rowHeight);

	world.Lightmaps.Width = LightmapPageWidth;
	world.Lightmaps.Height = pageHeight;
	world.Lightmaps.Rgba.assign(
		static_cast<std::size_t>(LightmapPageWidth) * static_cast<std::size_t>(pageHeight) * 4, std::byte{255});

	for (const auto& plan : lightmapPlans)
	{
		CopyLightmap(file, file.Faces[plan.FaceIndex], plan.Layout, world.Lightmaps.Rgba, LightmapPageWidth);
	}

	std::unordered_map<std::size_t, const LightmapLayout*> layoutByFace;

	for (const auto& plan : lightmapPlans)
	{
		layoutByFace.emplace(plan.FaceIndex, &plan.Layout);
	}

	// 3) Surfaces.
	std::size_t skippedTexInfo = 0;
	std::size_t skippedTexture = 0;
	std::size_t skippedGeometry = 0;
	std::size_t skippedSky = 0;

	for (std::size_t faceIndex = 0; faceIndex < file.Faces.size(); ++faceIndex)
	{
		const auto& face = file.Faces[faceIndex];

		if (face.TexInfo < 0 || static_cast<std::size_t>(face.TexInfo) >= file.TexInfos.size())
		{
			++skippedTexInfo;
			continue;
		}

		const auto& texInfo = file.TexInfos[static_cast<std::size_t>(face.TexInfo)];

		if (texInfo.MipTexture < 0 || static_cast<std::size_t>(texInfo.MipTexture) >= file.Textures.size())
		{
			++skippedTexture;
			continue;
		}

		const auto& texture = file.Textures[static_cast<std::size_t>(texInfo.MipTexture)];

		if (!texture.IsUsed())
		{
			++skippedTexture;
			continue;
		}

		const auto geometry = GetFaceGeometry(file, face);

		if (!geometry.Valid)
		{
			++skippedGeometry;
			continue;
		}

		const auto lookupName = GetTextureLookupName(texture.Name);

		WorldSurface surface;

		surface.TextureName = lookupName;
		surface.DisplayName = texture.Name;
		surface.FaceIndex = static_cast<int>(faceIndex);
		surface.TexInfoIndex = face.TexInfo;
		surface.Masked = texture.IsMasked();

		if (IsSkyTextureName(lookupName))
		{
			if (!options.BuildSky)
			{
				++skippedSky;
				continue;
			}

			surface.Kind = SurfaceKind::Sky;
		}
		else if (IsToolTexture(lookupName) || IsToolTexture(texture.Name))
		{
			surface.Kind = SurfaceKind::Special;
			surface.Alpha = SpecialTextureAlpha;
		}
		else if (IsWaterTextureName(texture.Name))
		{
			surface.Kind = SurfaceKind::Water;
			surface.Alpha = WaterAlpha;
		}

		const auto* layout = layoutByFace.count(faceIndex) != 0 ? layoutByFace[faceIndex] : nullptr;

		surface.Fullbright = layout == nullptr;

		const auto width = static_cast<float>(std::max(1u, texture.Width));
		const auto height = static_cast<float>(std::max(1u, texture.Height));

		for (int i = 0; i < geometry.Count; ++i)
		{
			const auto& point = geometry.Points[static_cast<std::size_t>(i)];

			WorldVertex vertex;

			vertex.Position = point;

			vertex.TexCoord = {
				(point.x * texInfo.Vecs[0][0] + point.y * texInfo.Vecs[0][1] + point.z * texInfo.Vecs[0][2]
					+ texInfo.Vecs[0][3]) / width,
				(point.x * texInfo.Vecs[1][0] + point.y * texInfo.Vecs[1][1] + point.z * texInfo.Vecs[1][2]
					+ texInfo.Vecs[1][3]) / height};

			if (layout)
			{
				const float s = point.x * texInfo.Vecs[0][0] + point.y * texInfo.Vecs[0][1]
					+ point.z * texInfo.Vecs[0][2] + texInfo.Vecs[0][3];

				const float t = point.x * texInfo.Vecs[1][0] + point.y * texInfo.Vecs[1][1]
					+ point.z * texInfo.Vecs[1][2] + texInfo.Vecs[1][3];

				// Atlas texel for this vertex; normalized to 0..1 once the page height is known.
				vertex.LightCoord = {
					static_cast<float>(layout->X) + s / LightmapBlockSize
						- static_cast<float>(layout->BlockMinS) + 0.5f,
					static_cast<float>(layout->Y) + t / LightmapBlockSize
						- static_cast<float>(layout->BlockMinT) + 0.5f};
			}

			surface.Vertices.push_back(vertex);
		}

		switch (surface.Kind)
		{
		case SurfaceKind::Opaque: world.Opaque.push_back(std::move(surface)); break;
		case SurfaceKind::Water: world.Transparent.push_back(std::move(surface)); break;
		case SurfaceKind::Sky: world.Sky.push_back(std::move(surface)); break;
		case SurfaceKind::Special: world.Special.push_back(std::move(surface)); break;
		}
	}

	// 4) World bounds from the model list and the start position from the entity lump.
	if (!file.Models.empty())
	{
		world.Mins = ReadPoint(file.Models.front().Mins);
		world.Maxs = ReadPoint(file.Models.front().Maxs);
	}

	if (const auto* start = file.FindFirstEntity("info_player_start"); start)
	{
		ParseVector(FindValue(*start, "origin"), world.StartOrigin);

		// Point entities use a single "angle" (yaw); brush entities use "angles" (pitch yaw roll).
		if (const auto* angles = FindValue(*start, "angles"); angles)
		{
			ParseAngles(angles, world.StartPitch, world.StartYaw);
		}
		else if (const auto* angle = FindValue(*start, "angle"); angle)
		{
			std::sscanf(angle->c_str(), "%f", &world.StartYaw);
		}
	}

	// 4a) Studio models: record the reference so the plugin can list them.
	{
		for (const auto& entity : file.Entities)
		{
			const auto className = entity.GetClassName();

			std::string modelName;

			if (const auto* model = FindValue(entity, "model"); model)
			{
				if (model->size() < 4
					|| (model->compare(model->size() - 4, 4, ".mdl") != 0
						&& model->compare(model->size() - 4, 4, ".MDL") != 0))
				{
					continue;
				}

				modelName = *model;
			}
			else if (const auto fallback = GetDefaultModelForClass(className); !fallback.empty())
			{
				// Monsters get their model from the class, the map usually has no model key.
				modelName = std::string{fallback};
			}
			else
			{
				continue;
			}

			WorldModel entry;
			entry.Name = std::move(modelName);
			entry.ClassName = std::string{className};

			ParseVector(FindValue(entity, "origin"), entry.Origin);

			// Models use "angles" for brush entities and "angle" for point entities.
			float pitch = 0.f;
			float yaw = 0.f;

			if (const auto* angles = FindValue(entity, "angles"); angles)
			{
				ParseAngles(angles, pitch, yaw);
			}
			else if (const auto* angle = FindValue(entity, "angle"); angle)
			{
				std::sscanf(angle->c_str(), "%f", &yaw);
			}

			entry.Angles = {pitch, yaw, 0.f};

			world.Models.push_back(std::move(entry));
		}
	}

	// 4b) Sprite entities: record the reference, the plugin loads the file.
	{
		for (const auto& entity : file.Entities)
		{
			const auto* model = FindValue(entity, "model");

			if (!model || model->empty())
			{
				continue;
			}

			// Only sprite paths; brush models are "*N" and studio models are ".mdl".
			if (model->size() < 4)
			{
				continue;
			}

			std::string extension = model->substr(model->size() - 4);

			for (auto& character : extension)
			{
				character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
			}

			if (extension != ".spr")
			{
				continue;
			}

			glm::vec3 origin{};

			if (!ParseVector(FindValue(entity, "origin"), origin))
			{
				continue;
			}

			WorldSprite sprite;
			sprite.Name = *model;
			sprite.ClassName = std::string{entity.GetClassName()};
			sprite.Origin = origin;

			if (const auto* framerate = FindValue(entity, "framerate"); framerate)
			{
				float value = 0.f;

				if (std::sscanf(framerate->c_str(), "%f", &value) == 1 && value > 0.f)
				{
					sprite.Framerate = value;
				}
			}

			if (const auto* scale = FindValue(entity, "scale"); scale)
			{
				float value = 1.f;

				if (std::sscanf(scale->c_str(), "%f", &value) == 1 && value > 0.f)
				{
					sprite.Scale = value;
				}
			}

			world.Sprites.push_back(std::move(sprite));
		}
	}

	// 5) Entity markers (class name + origin), enough to show where things are.
	if (options.BuildMarkers)
	{
		for (const auto& entity : file.Entities)
		{
			if (world.Markers.size() >= options.MaxMarkers)
			{
				world.Warnings.push_back(fmt::format("Stopped collecting entity markers after {}",
					options.MaxMarkers));
				break;
			}

			glm::vec3 origin{};

			if (!ParseVector(FindValue(entity, "origin"), origin))
			{
				continue;
			}

			const auto className = entity.GetClassName();

			WorldMarker marker;
			marker.ClassName = std::string{className};
			marker.Origin = origin;
			marker.Kind = ClassifyMarker(className);
			marker.KeyValues = entity.KeyValues;

			if (const auto* model = FindValue(entity, "model"); model)
			{
				marker.Model = *model;

				// Brush entities are visible through their faces; icons are for the rest.
				if (!model->empty() && model->front() == '*')
				{
					continue;
				}
			}

			if (const auto* scale = FindValue(entity, "scale"); scale)
			{
				float value = 1.f;

				if (std::sscanf(scale->c_str(), "%f", &value) == 1 && value > 0.f)
				{
					marker.Radius = std::max(6.f, 12.f * value);
				}
			}

			float pitch = 0;
			ParseAngles(FindValue(entity, "angles"), pitch, marker.Yaw);

			world.Markers.push_back(std::move(marker));
		}
	}

	// Normalize the lightmap atlas coordinates once the page height is final.
	if (skippedTexInfo || skippedTexture || skippedGeometry || skippedSky)
	{
		world.Warnings.push_back(fmt::format(
			"Skipped faces: {} without texinfo, {} without texture data, {} without geometry, {} sky faces",
			skippedTexInfo, skippedTexture, skippedGeometry, skippedSky));
	}

	if (world.Lightmaps.Width > 0 && world.Lightmaps.Height > 0)
	{
		const float invWidth = 1.0f / static_cast<float>(world.Lightmaps.Width);
		const float invHeight = 1.0f / static_cast<float>(world.Lightmaps.Height);

		const auto normalize = [&](std::vector<WorldSurface>& surfaces)
		{
			for (auto& surface : surfaces)
			{
				for (auto& vertex : surface.Vertices)
				{
					vertex.LightCoord.x *= invWidth;
					vertex.LightCoord.y *= invHeight;
				}
			}
		};

		normalize(world.Opaque);
		normalize(world.Transparent);
		normalize(world.Sky);
	}

	if (world.Opaque.empty() && world.Transparent.empty() && world.Sky.empty())
	{
		world.Warnings.push_back("No drawable surfaces were built");
	}

	return world;
}
}

namespace bsp
{
namespace
{
/**
*\t@brief Möller-Trumbore ray/triangle test.
*/
bool RayTriangle(const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& v0, const glm::vec3& v1,
	const glm::vec3& v2, float& distance)
{
	const glm::vec3 edge1 = v1 - v0;
	const glm::vec3 edge2 = v2 - v0;

	const glm::vec3 pvec = glm::cross(direction, edge2);

	const float determinant = glm::dot(edge1, pvec);

	if (std::abs(determinant) < 1e-6f)
	{
		return false;
	}

	const float inverse = 1.f / determinant;

	const glm::vec3 tvec = origin - v0;

	const float u = glm::dot(tvec, pvec) * inverse;

	if (u < 0.f || u > 1.f)
	{
		return false;
	}

	const glm::vec3 qvec = glm::cross(tvec, edge1);

	const float v = glm::dot(direction, qvec) * inverse;

	if (v < 0.f || u + v > 1.f)
	{
		return false;
	}

	const float hit = glm::dot(edge2, qvec) * inverse;

	if (hit <= 0.01f)
	{
		return false;
	}

	distance = hit;

	return true;
}

bool RayCastSurfaces(const std::vector<WorldSurface>& surfaces, const glm::vec3& origin, const glm::vec3& direction,
	float& bestDistance, WorldPick& result)
{
	bool hit = false;

	for (const auto& surface : surfaces)
	{
		if (surface.Vertices.size() < 3)
		{
			continue;
		}

		const auto& first = surface.Vertices.front();

		for (std::size_t i = 1; i + 1 < surface.Vertices.size(); ++i)
		{
			float distance = 0.f;

			if (!RayTriangle(origin, direction, first.Position, surface.Vertices[i].Position,
				surface.Vertices[i + 1].Position, distance))
			{
				continue;
			}

			if (distance < bestDistance)
			{
				bestDistance = distance;

				result.FaceIndex = surface.FaceIndex;
				result.TexInfoIndex = surface.TexInfoIndex;
				result.MarkerIndex = -1;
				result.Distance = distance;
				result.Point = origin + direction * distance;

				hit = true;
			}
		}
	}

	return hit;
}
}

bool RayCastWorld(const BspWorld& world, const glm::vec3& origin, const glm::vec3& direction, WorldPick& result)
{
	float bestDistance = std::numeric_limits<float>::max();

	bool hitMarker = false;

	// Entity icons behave like spheres so they can be clicked even without geometry.
	for (std::size_t index = 0; index < world.Markers.size(); ++index)
	{
		const auto& marker = world.Markers[index];

		const glm::vec3 toCentre = marker.Origin - origin;
		const float along = glm::dot(toCentre, direction);

		if (along <= 0.f || along >= bestDistance)
		{
			continue;
		}

		const float distanceSquared = glm::dot(toCentre, toCentre) - along * along;

		const float radius = std::max(6.f, marker.Radius);

		if (distanceSquared > radius * radius)
		{
			continue;
		}

		bestDistance = along;

		result.MarkerIndex = static_cast<int>(index);
		result.FaceIndex = -1;
		result.TexInfoIndex = -1;
		result.Distance = along;
		result.Point = origin + direction * along;

		hitMarker = true;
	}

	bool hit = RayCastSurfaces(world.Opaque, origin, direction, bestDistance, result);

	hit = RayCastSurfaces(world.Special, origin, direction, bestDistance, result) || hit;
	hit = RayCastSurfaces(world.Transparent, origin, direction, bestDistance, result) || hit;
	hit = RayCastSurfaces(world.Sky, origin, direction, bestDistance, result) || hit;

	return hit || hitMarker;
}
}
