#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "formats/bsp/BspFile.hpp"
#include "graphics/Palette.hpp"

/**
*\t@brief Builds renderable world data from a loaded BSP file.
*\tPure CPU work (no Qt, no OpenGL), so it can be tested standalone. The renderer uploads the
*\ttextures and the lightmap page and draws the surfaces.
*/
namespace studiomdl
{
class EditableStudioModel;
}

namespace bsp
{
struct WorldVertex
{
	glm::vec3 Position{};
	glm::vec2 TexCoord{};
	/** @brief Lightmap coordinate in texels of the atlas; normalized after packing. */
	glm::vec2 LightCoord{};
};

enum class SurfaceKind
{
	/** @brief Drawn in the opaque pass, may still be alpha masked. */
	Opaque,
	/** @brief Water, slime or lava: drawn blended in the transparent pass. */
	Water,
	/** @brief Sky surface: drawn behind everything without depth writes. */
	Sky,
	/**
	*\t@brief Tool texture (trigger, origin, clip, ...) that the engine never draws.
	*\tRendered blended so the brush stays visible in the editor.
	*/
	Special,
};

struct WorldSurface
{
	/** @brief Name used to look up the texture (animation prefix removed). */
	std::string TextureName;
	/** @brief Name as stored in the BSP, e.g. "+0~light3a". */
	std::string DisplayName;
	SurfaceKind Kind{SurfaceKind::Opaque};
	bool Masked{false};
	/** @brief True when the face has no lightmap (lightofs == -1) and renders unlit. */
	bool Fullbright{false};
	/** @brief Opacity used by the blended pass; 1 for everything that is drawn opaque. */
	float Alpha{1.f};
	/** @brief Index of the source face in @ref BspFile::Faces, -1 if unknown. */
	int FaceIndex = -1;
	/** @brief Source face's texinfo index, -1 if unknown (used for flags and sizes). */
	int TexInfoIndex = -1;
	std::vector<WorldVertex> Vertices;
};

struct WorldTexture
{
	std::string Name;
	int Width = 0;
	int Height = 0;
	bool Masked = false;
	/** @brief Mip level 0, 8-bit palette indices, Width * Height bytes. */
	std::vector<std::byte> Mip0;
	/** @brief Palette this texture's indices refer to, taken from the miptex in the BSP. */
	graphics::RGBPalette Palette;
	/** @brief False if the miptex carried no palette; the viewer falls back to a shared one. */
	bool HasPalette = false;
};

struct LightmapPage
{
	int Width = 0;
	int Height = 0;
	std::vector<std::byte> Rgba;
};

/** @brief Rough category of an entity marker, used to pick an icon colour. */
enum class MarkerKind
{
	Unknown,
	Monster,
	Item,
	Weapon,
	Light,
	Trigger,
	Func,
	PlayerStart,
	Environment,
	Sound,
	Path,
};

/** @brief Colour an entity marker is drawn in, as RGB in the 0..1 range. */
struct MarkerColor
{
	float R = 1.f;
	float G = 1.f;
	float B = 1.f;
};

inline MarkerColor GetMarkerColor(MarkerKind kind)
{
	switch (kind)
	{
	case MarkerKind::Monster: return {1.0f, 0.45f, 0.1f};
	case MarkerKind::Item: return {0.3f, 1.0f, 0.35f};
	case MarkerKind::Weapon: return {0.2f, 0.85f, 0.85f};
	case MarkerKind::Light: return {1.0f, 0.95f, 0.25f};
	case MarkerKind::Trigger: return {1.0f, 0.2f, 0.55f};
	case MarkerKind::Func: return {0.55f, 0.55f, 1.0f};
	case MarkerKind::PlayerStart: return {0.25f, 0.5f, 1.0f};
	case MarkerKind::Environment: return {0.85f, 0.4f, 1.0f};
	case MarkerKind::Sound: return {0.6f, 1.0f, 0.9f};
	case MarkerKind::Path: return {0.75f, 0.75f, 0.75f};
	default: return {1.0f, 1.0f, 1.0f};
	}
}

/**
*\t@brief An entity the viewer shows as an icon: point entities, monsters, models,
*\ttriggers and everything else that has no brush geometry of its own.
*/
struct WorldMarker
{
	std::string ClassName;
	/** @brief Value of the entity's model key, empty for entities without one. */
	std::string Model;
	glm::vec3 Origin{};
	float Yaw = 0;
	MarkerKind Kind{MarkerKind::Unknown};
	/** @brief Half size of the icon in world units. */
	float Radius = 12.f;
	/** @brief All keyvalues, shown in the side panel when the icon is clicked. */
	std::vector<std::pair<std::string, std::string>> KeyValues;

	/** @brief Icon sprite (e.g. "sprites/light.spr" from sprites.pak), set by the plugin. */
	bool HasIcon = false;
	int IconWidth = 0;
	int IconHeight = 0;
	std::vector<std::byte> IconRgba;
};

/**
*\t@brief A studio model (.mdl) referenced by an entity, e.g. a monster or an item.
*\tThe builder records the reference; the plugin resolves the file.
*/
struct WorldModel
{
	/** @brief Value of the entity's "model" key, e.g. "models/houndeye.mdl". */
	std::string Name;
	std::string ClassName;
	glm::vec3 Origin{};
	glm::vec3 Angles{};
	/** @brief Set once the file was resolved. */
	bool Found = false;
	/** @brief Model name stored in the MDL header. */
	std::string HeaderName;
	std::size_t FileSize = 0;
	int Bones = 0;
	int Sequences = 0;
	int BodyParts = 0;
	std::string Error;
	/**
	*\t@brief Decoded model, set by the plugin. Shared between entities that use the same file;
	*\towned by the asset, not by the world.
	*/
	studiomdl::EditableStudioModel* StudioModel = nullptr;
};

/** @brief One decoded sprite frame: RGBA8888 pixels plus playback duration. */
struct WorldSpriteFrame
{
	int Width = 0;
	int Height = 0;
	float Duration = 0.1f;
	std::vector<std::byte> Rgba;
};

/**
*\t@brief A sprite referenced by an entity (env_sprite, cycler_sprite, item_*, ...).
*\tThe builder only records the reference; the plugin resolves and decodes the file.
*/
struct WorldSprite
{
	/** @brief Value of the entity's "model" key, e.g. "sprites/glow01.spr". */
	std::string Name;
	std::string ClassName;
	glm::vec3 Origin{};
	/** @brief Entity "scale" key, 1 if absent. */
	float Scale = 1.f;

	/** @brief Entity "framerate" override in frames per second; 0 uses the sprite's intervals. */
	float Framerate = 0.f;

	/** @brief Set once the file was resolved and decoded. */
	bool Loaded = false;
	std::string Error;
	/** @brief SPR_ADDITIVE sprites are drawn additively like the engine does. */
	bool Additive = false;
	/** @brief SPR_RANDOM starts each sprite at a random point of the animation. */
	bool RandomPhase = false;
	/** @brief All decoded frames in playback order. */
	std::vector<WorldSpriteFrame> Frames;
};

struct BspWorld
{
	std::vector<WorldSurface> Opaque;
	std::vector<WorldSurface> Transparent;
	std::vector<WorldSurface> Sky;
	/** @brief Trigger/origin/clip brushes: the engine hides them, the viewer shows them faintly. */
	std::vector<WorldSurface> Special;
	std::vector<WorldTexture> Textures;
	LightmapPage Lightmaps;
	std::vector<WorldMarker> Markers;
	/** @brief Sprite entities: listed in the Sprites tab and drawn as billboards. */
	std::vector<WorldSprite> Sprites;
	/** @brief Studio models referenced by entities, listed in the Models tab. */
	std::vector<WorldModel> Models;

	glm::vec3 Mins{};
	glm::vec3 Maxs{};

	glm::vec3 StartOrigin{};
	float StartPitch = 0;
	float StartYaw = 0;

	std::vector<std::string> Warnings;

	std::size_t GetSurfaceCount() const
	{
		return Opaque.size() + Transparent.size() + Sky.size() + Special.size();
	}
};

/** @brief Opacity of tool textures such as AAATRIGGER and ORIGIN. */
inline constexpr float SpecialTextureAlpha = 0.4f;

/** @brief Opacity of liquid surfaces. */
inline constexpr float WaterAlpha = 0.55f;

/** @brief Whether the texture marks a brush the engine does not render (triggers, clip, origin). */
bool IsToolTexture(std::string_view name);

/** @brief Result of a pick (click) into the world. */
struct WorldPick
{
	/** @brief Face that was hit, index into @ref BspFile::Faces. */
	int FaceIndex = -1;
	/** @brief Entity marker that was hit, index into @ref BspWorld::Markers, -1 if none. */
	int MarkerIndex = -1;
	int TexInfoIndex = -1;
	/** @brief Distance along the ray in world units. */
	float Distance = 0.f;
	glm::vec3 Point{};
};

/**
*\t@brief Finds the closest face hit by a ray (Möller-Trumbore over the polygon fans).
*\t@param origin Ray origin, usually the camera position.
*\t@param direction Normalized ray direction.
*\t@param result Nearest hit; untouched when nothing was hit.
*\t@return True if a face was hit.
*/
bool RayCastWorld(const BspWorld& world, const glm::vec3& origin, const glm::vec3& direction, WorldPick& result);

struct WorldBuildOptions
{
	bool BuildLightmaps = true;
	bool BuildSky = true;
	bool BuildMarkers = true;
	/** @brief Upper bound for entity markers so a pathological map cannot exhaust memory. */
	std::size_t MaxMarkers = 2000;
};

BspWorld BuildWorld(const BspFile& file, const WorldBuildOptions& options = {});

bool IsSkyTextureName(std::string_view name);

bool IsWaterTextureName(std::string_view name);

/**
*\t@brief Returns the lookup name for a texture: GoldSrc stores animated frames as "+0name".
*/
std::string GetTextureLookupName(std::string_view name);
}
