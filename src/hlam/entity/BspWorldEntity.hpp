#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "entity/BaseEntity.hpp"

#include "formats/bsp/BspWorldBuilder.hpp"

#include "graphics/Camera.hpp"
#include "graphics/Palette.hpp"

/**
*\t@brief Draws a BSP world: sky, opaque geometry with textures, additive lightmaps and
*\tblended liquids.
*\tTextures and the lightmap atlas are uploaded through the shared TextureLoader, so the
*\tentity renders inside the application's single OpenGL context. The renderer uses the fixed
*\tfunction pipeline (GL 1.1) the rest of the application uses: lightmaps are a second
*\tadditive pass instead of multi-texturing, water is a blended pass.
*/
/** @brief One uploaded sprite with all of its frames, drawn as a camera-facing billboard. */
struct SpriteTexture
{
	/** @brief One GL texture per animation frame. */
	std::vector<GLuint> Frames;
	std::vector<float> Durations;
	float TotalDuration = 0.f;
	/** @brief Random start offset so SPR_RANDOM sprites are not in lockstep. */
	float Phase = 0.f;
	glm::vec3 Origin{};
	float Scale = 1.f;
	int Width = 0;
	int Height = 0;
	bool Additive = false;
};

class BspWorldEntity final : public BaseEntity
{
	DECLARE_CLASS(BspWorldEntity, BaseEntity);

public:
	BspWorldEntity(EntityContext* context, bsp::BspWorld&& world, const graphics::RGBPalette& palette);

	~BspWorldEntity() override;

	void Spawn() override;

	RenderPasses GetRenderPasses() const override;

	void Draw(graphics::SceneContext& sc, RenderPasses renderPass) override;

	void CreateDeviceObjects(graphics::SceneContext& sc) override;

	void DestroyDeviceObjects(graphics::SceneContext& sc) override;

	const bsp::BspWorld& GetWorld() const { return _world; }

	bool AreLightmapsVisible() const { return _showLightmaps; }

	/** @brief Whether trigger/origin/clip brushes are drawn blended. */
	bool AreSpecialTexturesVisible() const { return _showSpecial; }

	/** @brief Whether entity sprites are drawn. */
	bool AreSpritesVisible() const { return _showSprites; }

	void SetShowSprites(bool value) { _showSprites = value; }

	/** @brief Whether entity models are drawn. */
	void SetShowModels(bool value) { _showModels = value; }

	bool AreModelsVisible() const { return _showModels; }

	/** @brief Whether entity icons are drawn. */
	void SetShowMarkers(bool value) { _showMarkers = value; }

	bool AreMarkersVisible() const { return _showMarkers; }

	/**
	*\t@brief Camera used to orient the sprite billboards towards the viewer.
	*\tSprites are 2D art, so every SPR effect is drawn screen-aligned regardless of the
	*\torientation stored in the file.
	*/
	void SetCamera(const graphics::Camera* camera) { _camera = camera; }

	/**
	*\t@brief Marks the picked face and the brush it belongs to.
	*\t@param faceIndex Face under the cursor, -1 clears the selection.
	*\t@param firstFace First face of the brush model, -1 if unknown.
	*\t@param numFaces Number of faces of the brush model.
	*/
	void SetSelection(int faceIndex, int firstFace, int numFaces)
	{
		_highlightFace = faceIndex;
		_highlightFirstFace = firstFace;
		_highlightNumFaces = numFaces;
	}

	void SetShowSpecialTextures(bool value) { _showSpecial = value; }

	void SetShowLightmaps(bool value) { _showLightmaps = value; }

	bool IsSkyVisible() const { return _showSky; }

	void SetShowSky(bool value) { _showSky = value; }

	bool IsWaterVisible() const { return _showWater; }

	void SetShowWater(bool value) { _showWater = value; }

private:
	/**
	*\t@brief Emits a polygon as a triangle fan around its centroid.
	*\t@param lightmapCoordinates Emit lightmap instead of texture coordinates.
	*/
	void DrawPolygon(graphics::SceneContext& sc, const std::vector<bsp::WorldVertex>& vertices,
		bool lightmapCoordinates);

	void DrawTexturedSurfaces(graphics::SceneContext& sc, const std::vector<bsp::WorldSurface>& surfaces);

	/**
	*\t@brief Draws the map's sprites as camera-facing quads.
	*/
	void DrawSprites(graphics::SceneContext& sc);

	/**
	*\t@brief Draws the studio models (.mdl) the map's entities reference.
	*/
	void DrawModels(graphics::SceneContext& sc);

	/**
	*\t@brief Tints the selected brush and the picked face over the finished scene.
	*/
	void DrawHighlight(graphics::SceneContext& sc);

	/**
	*\t@brief Draws an icon for every entity that has no brush geometry (monsters, items,
	*\tlógicos, light, triggers, ...). Icons ignore depth so they stay visible inside geometry.
	*/
	void DrawMarkers(graphics::SceneContext& sc);

	void DrawLightmaps(graphics::SceneContext& sc);

	GLuint FindTexture(const std::string& name) const;

	bsp::BspWorld _world;

	graphics::RGBPalette _palette;

	std::unordered_map<std::string, GLuint> _textures;

	GLuint _lightmapTexture = 0;

	bool _showLightmaps = true;

	bool _showSpecial = true;

	bool _showSprites = true;

	bool _showMarkers = true;

	bool _showModels = true;

	/** @brief Models whose textures were uploaded for this GL context. */
	std::vector<studiomdl::EditableStudioModel*> _modelsWithTextures;

	/** @brief Half size of an entity icon in screen pixels. */
	static constexpr float IconPixelRadius = 11.f;

	/** @brief Half size of the fallback diamond for entities without an icon sprite. */
	static constexpr float DiamondPixelRadius = 6.f;

	/** @brief Markers farther away than this are not drawn, to keep the frame time sane. */
	static constexpr float MaxMarkerDistance = 3500.f;

	/** @brief Upper bound of icons drawn per frame. */
	static constexpr std::size_t MaxDrawnMarkers = 400;

	/** @brief Icon size in pixels at minimum, so distant entities stay clickable. */
	static constexpr float MinMarkerPixelSize = 6.f;

	std::vector<SpriteTexture> _spriteTextures;

	/** @brief One icon texture per marker, 0 when the entity has no icon sprite. */
	std::vector<GLuint> _markerIcons;

	const graphics::Camera* _camera = nullptr;

	int _highlightFace = -1;
	int _highlightFirstFace = -1;
	int _highlightNumFaces = 0;

	bool _showSky = true;

	bool _showWater = true;
};
