#include <string>
#include <cmath>
#include <cstdlib>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <QOpenGLFunctions_1_1>

#include "entity/BspWorldEntity.hpp"

#include "graphics/SceneContext.hpp"
#include "graphics/GraphicsUtils.hpp"
#include "graphics/TextureLoader.hpp"

#include "formats/studiomodel/EditableStudioModel.hpp"
#include "formats/studiomodel/ModelRenderInfo.hpp"
#include "formats/studiomodel/StudioModelRenderer.hpp"
#include "utility/WorldTime.hpp"

BspWorldEntity::BspWorldEntity(EntityContext* context, bsp::BspWorld&& world,
	const graphics::RGBPalette& palette)
	: _world{std::move(world)}
	, _palette{palette}
{
	SetEntityContext(context);
}

BspWorldEntity::~BspWorldEntity() = default;

void BspWorldEntity::Spawn()
{
}

RenderPasses BspWorldEntity::GetRenderPasses() const
{
	return RenderPass::Standard;
}

GLuint BspWorldEntity::FindTexture(const std::string& name) const
{
	const auto it = _textures.find(name);

	return it != _textures.end() ? it->second : 0;
}

void BspWorldEntity::CreateDeviceObjects(graphics::SceneContext& sc)
{
	DestroyDeviceObjects(sc);

	for (const auto& texture : _world.Textures)
	{
		const auto pixelCount = static_cast<std::size_t>(texture.Width) * static_cast<std::size_t>(texture.Height);

		if (texture.Width <= 0 || texture.Height <= 0 || texture.Mip0.size() != pixelCount)
		{
			continue;
		}

		const GLuint textureId = sc.TexLoader->CreateTexture();

		// GoldSrc world textures carry their own palette after the mip chain.
		const auto& palette = texture.HasPalette ? texture.Palette : _palette;

		sc.TexLoader->UploadIndexed8(textureId, texture.Width, texture.Height,
			reinterpret_cast<const std::byte*>(texture.Mip0.data()), palette, true, texture.Masked);

		_textures.emplace(texture.Name, textureId);
	}

	_modelsWithTextures.clear();

	for (const auto& model : _world.Models)
	{
		if (!model.StudioModel
			|| std::find(_modelsWithTextures.begin(), _modelsWithTextures.end(), model.StudioModel) != _modelsWithTextures.end())
		{
			continue;
		}

		model.StudioModel->CreateTextures(*sc.TexLoader);

		_modelsWithTextures.push_back(model.StudioModel);
	}

	_markerIcons.clear();
	_markerIcons.resize(_world.Markers.size(), 0);

	for (std::size_t index = 0; index < _world.Markers.size(); ++index)
	{
		const auto& marker = _world.Markers[index];

		if (!marker.HasIcon || marker.IconWidth <= 0 || marker.IconHeight <= 0)
		{
			continue;
		}

		const auto expected = static_cast<std::size_t>(marker.IconWidth) * static_cast<std::size_t>(marker.IconHeight) * 4;

		if (marker.IconRgba.size() != expected)
		{
			continue;
		}

		const GLuint texture = sc.TexLoader->CreateTexture();

		sc.TexLoader->UploadRGBA8888(texture, marker.IconWidth, marker.IconHeight, marker.IconRgba.data(),
			false, false);

		_markerIcons[index] = texture;
	}

	_spriteTextures.clear();

	for (const auto& sprite : _world.Sprites)
	{
		if (!sprite.Loaded || sprite.Frames.empty())
		{
			continue;
		}

		SpriteTexture entry;
		entry.Origin = sprite.Origin;
		entry.Scale = sprite.Scale > 0.f ? sprite.Scale : 1.f;
		entry.Additive = sprite.Additive;
		entry.Width = sprite.Frames.front().Width;
		entry.Height = sprite.Frames.front().Height;

		for (const auto& frame : sprite.Frames)
		{
			const auto expected = static_cast<std::size_t>(frame.Width) * static_cast<std::size_t>(frame.Height) * 4;

			if (frame.Width <= 0 || frame.Height <= 0 || frame.Rgba.size() != expected)
			{
				continue;
			}

			const GLuint texture = sc.TexLoader->CreateTexture();

			sc.TexLoader->UploadRGBA8888(texture, frame.Width, frame.Height, frame.Rgba.data(), false, false);

			entry.Frames.push_back(texture);
			entry.Durations.push_back(frame.Duration > 0.f ? frame.Duration : 0.1f);
			entry.TotalDuration += entry.Durations.back();
		}

		if (entry.Frames.empty() || entry.TotalDuration <= 0.f)
		{
			continue;
		}

		if (sprite.RandomPhase)
		{
			// Deterministic from the origin so the phase is stable across frames.
			const auto seed = static_cast<std::size_t>(std::abs(sprite.Origin.x * 7.3f + sprite.Origin.y * 13.1f
				+ sprite.Origin.z * 3.7f));

			entry.Phase = std::fmod(static_cast<float>(seed % 1000) / 1000.f, 1.f) * entry.TotalDuration;
		}

		_spriteTextures.push_back(std::move(entry));
	}

	if (_world.Lightmaps.Width > 0 && _world.Lightmaps.Height > 0 && !_world.Lightmaps.Rgba.empty())
	{
		_lightmapTexture = sc.TexLoader->CreateTexture();

		sc.TexLoader->UploadRGBA8888(_lightmapTexture, _world.Lightmaps.Width, _world.Lightmaps.Height,
			_world.Lightmaps.Rgba.data(), false, false);
	}
}

void BspWorldEntity::DestroyDeviceObjects(graphics::SceneContext& sc)
{
	for (const auto& [name, textureId] : _textures)
	{
		sc.TexLoader->DeleteTexture(textureId);
	}

	_textures.clear();

	for (auto* model : _modelsWithTextures)
	{
		model->DeleteTextures(*sc.TexLoader);
	}

	_modelsWithTextures.clear();

	for (const GLuint texture : _markerIcons)
	{
		if (texture)
		{
			sc.TexLoader->DeleteTexture(texture);
		}
	}

	_markerIcons.clear();

	for (auto& sprite : _spriteTextures)
	{
		for (const GLuint texture : sprite.Frames)
		{
			sc.TexLoader->DeleteTexture(texture);
		}
	}

	_spriteTextures.clear();

	if (_lightmapTexture)
	{
		sc.TexLoader->DeleteTexture(_lightmapTexture);

		_lightmapTexture = 0;
	}
}

void BspWorldEntity::Draw(graphics::SceneContext& sc, RenderPasses renderPass)
{
	if ((renderPass & RenderPass::Standard) == 0)
	{
		return;
	}

	auto* opengl = sc.OpenGLFunctions;

	// The world is drawn with fixed function state; leave the pipeline as we found it.
	opengl->glDisable(GL_CULL_FACE);
	opengl->glEnable(GL_TEXTURE_2D);
	opengl->glEnable(GL_DEPTH_TEST);
	opengl->glEnable(GL_ALPHA_TEST);
	opengl->glAlphaFunc(GL_GREATER, 0.5f);
	opengl->glDisable(GL_BLEND);
	opengl->glDepthMask(GL_TRUE);
	opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

	// Sky first: drawn without depth so the map geometry covers it.
	if (_showSky && !_world.Sky.empty())
	{
		opengl->glDisable(GL_DEPTH_TEST);

		DrawTexturedSurfaces(sc, _world.Sky);

		opengl->glEnable(GL_DEPTH_TEST);
	}

	DrawTexturedSurfaces(sc, _world.Opaque);

	if (_showLightmaps && _lightmapTexture)
	{
		DrawLightmaps(sc);
	}

	if (_highlightFace >= 0)
	{
		DrawHighlight(sc);
	}

	if (_showModels && !_world.Models.empty())
	{
		DrawModels(sc);
	}

	if (_showMarkers && !_world.Markers.empty())
	{
		DrawMarkers(sc);
	}

	if (_showSprites && !_spriteTextures.empty())
	{
		DrawSprites(sc);
	}

	// Trigger, origin, clip and the other tool textures: the engine hides them entirely.
	// They are drawn without depth testing so brushes that sit inside walls or above the
	// ceiling stay visible; otherwise they would be invisible in normal editing views.
	if (_showSpecial && !_world.Special.empty())
	{
		// The alpha test would discard every fragment below 0.5 alpha, i.e. the whole pass.
		opengl->glDisable(GL_ALPHA_TEST);

		// Trigger brushes usually coincide with the room's walls; GL_LEQUAL keeps them visible
		// there while brushes buried inside solid geometry stay hidden.
		GLint previousDepthFunc = GL_LESS;
		opengl->glGetIntegerv(GL_DEPTH_FUNC, &previousDepthFunc);
		opengl->glDepthFunc(GL_LEQUAL);

		opengl->glDepthMask(GL_FALSE);
		opengl->glEnable(GL_BLEND);
		opengl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		opengl->glColor4f(1.0f, 1.0f, 1.0f, bsp::SpecialTextureAlpha);

		DrawTexturedSurfaces(sc, _world.Special);

		opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
		opengl->glDisable(GL_BLEND);
		opengl->glEnable(GL_ALPHA_TEST);
		opengl->glDepthFunc(previousDepthFunc);
		opengl->glDepthMask(GL_TRUE);
	}

	if (_showWater && !_world.Transparent.empty())
	{
		opengl->glDisable(GL_ALPHA_TEST);
		opengl->glDepthMask(GL_FALSE);
		opengl->glEnable(GL_BLEND);
		opengl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		opengl->glColor4f(1.0f, 1.0f, 1.0f, bsp::WaterAlpha);

		DrawTexturedSurfaces(sc, _world.Transparent);

		opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
		opengl->glDisable(GL_BLEND);
		opengl->glEnable(GL_ALPHA_TEST);
		opengl->glDepthMask(GL_TRUE);
	}
}

void BspWorldEntity::DrawModels(graphics::SceneContext& sc)
{
	auto* renderer = GetContext() ? GetContext()->StudioModelRenderer : nullptr;

	if (!renderer)
	{
		return;
	}

	for (const auto& model : _world.Models)
	{
		if (!model.StudioModel)
		{
			continue;
		}

		graphics::SetupRenderMode(sc.OpenGLFunctions, RenderMode::TEXTURE_SHADED, true);

		// GoldSrc models wind clockwise, so the outside surfaces are GL back faces:
		// cull the front faces or the model is drawn inside out (looks mirrored).
		sc.OpenGLFunctions->glCullFace(GL_FRONT);

		studiomdl::ModelRenderInfo info;

		info.Origin = model.Origin;
		info.Angles = model.Angles;
		info.Scale = {1.f, 1.f, 1.f};
		info.Model = model.StudioModel;
		info.Transparency = 1.f;
		info.Sequence = 0;
		info.Frame = 0.f;
		info.Bodygroup = 0;
		info.Skin = 0;
		info.Mouth = 0;
		info.Blender.fill(0);
		info.Controller.fill(0);

		renderer->DrawModel(info, 0.f, renderer::DrawFlag::NONE);
	}

	sc.OpenGLFunctions->glCullFace(GL_BACK);
	sc.OpenGLFunctions->glDisable(GL_CULL_FACE);
}

void BspWorldEntity::DrawMarkers(graphics::SceneContext& sc)
{
	auto* opengl = sc.OpenGLFunctions;

	glm::vec3 right{1.f, 0.f, 0.f};
	glm::vec3 up{0.f, 0.f, 1.f};

	if (_camera)
	{
		right = -glm::normalize(_camera->GetRightVector());
		up = glm::normalize(_camera->GetUpVector());
	}

	opengl->glDisable(GL_TEXTURE_2D);
	opengl->glDisable(GL_ALPHA_TEST);
	opengl->glDisable(GL_DEPTH_TEST);
	opengl->glDepthMask(GL_FALSE);
	opengl->glEnable(GL_BLEND);
	opengl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// Icons keep a constant on-screen size, like the editor's entity icons.
	const float viewportHeight = sc.WindowHeight > 0 ? static_cast<float>(sc.WindowHeight) : 600.f;

	const float halfFov = _camera ? glm::radians(_camera->GetFieldOfView()) * 0.5f : glm::radians(32.5f);

	const glm::vec3 eye = _camera ? _camera->GetOrigin() : glm::vec3{0.f};

	// A drawn model already marks its entity, so the icon would only clutter the view.
	std::vector<glm::vec3> modelOrigins;

	for (const auto& model : _world.Models)
	{
		if (model.StudioModel)
		{
			modelOrigins.push_back(model.Origin);
		}
	}

	const auto hasModelAt = [&modelOrigins](const glm::vec3& origin)
	{
		for (const auto& candidate : modelOrigins)
		{
			if (glm::distance(candidate, origin) < 1.f)
			{
				return true;
			}
		}

		return false;
	};

	std::size_t drawn = 0;

	for (std::size_t markerIndex = 0; markerIndex < _world.Markers.size(); ++markerIndex)
	{
		if (drawn >= MaxDrawnMarkers)
		{
			break;
		}

		const auto& marker = _world.Markers[markerIndex];

		if (glm::length(marker.Origin - eye) > MaxMarkerDistance || hasModelAt(marker.Origin))
		{
			continue;
		}

		++drawn;

		const auto colour = bsp::GetMarkerColor(marker.Kind);

		const float distance = glm::length(marker.Origin - eye);

		const float worldPerPixel = 2.f * distance * std::tan(halfFov) / viewportHeight;

		const bool hasIcon = markerIndex < _markerIcons.size() && _markerIcons[markerIndex] != 0;

		const float pixelRadius = hasIcon ? IconPixelRadius : DiamondPixelRadius;

		const float radius = std::clamp(pixelRadius * worldPerPixel, 2.f, 128.f);

		const glm::vec3 horizontal = right * radius;
		const glm::vec3 vertical = up * radius;

		// Diamond: corner order must stay convex, otherwise GL_QUADS draws a bow-tie.
		const glm::vec3 left = marker.Origin - horizontal;
		const glm::vec3 top = marker.Origin + vertical;
		const glm::vec3 rightPoint = marker.Origin + horizontal;
		const glm::vec3 bottom = marker.Origin - vertical;

		opengl->glColor4f(colour.R, colour.G, colour.B, 0.45f);

		opengl->glBegin(GL_QUADS);
		opengl->glVertex3f(left.x, left.y, left.z);
		opengl->glVertex3f(top.x, top.y, top.z);
		opengl->glVertex3f(rightPoint.x, rightPoint.y, rightPoint.z);
		opengl->glVertex3f(bottom.x, bottom.y, bottom.z);
		opengl->glEnd();

		// Entity icon from sprites.pak on top of the coloured diamond.
		const GLuint icon = markerIndex < _markerIcons.size() ? _markerIcons[markerIndex] : 0;

		if (icon)
		{
			// Icons are drawn on an axis-aligned square, not on the diamond.
			const glm::vec3 bottomLeft = marker.Origin - horizontal - vertical;
			const glm::vec3 topLeft = marker.Origin - horizontal + vertical;
			const glm::vec3 topRight = marker.Origin + horizontal + vertical;
			const glm::vec3 bottomRight = marker.Origin + horizontal - vertical;

			opengl->glEnable(GL_TEXTURE_2D);
			opengl->glBindTexture(GL_TEXTURE_2D, icon);
			opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

			opengl->glBegin(GL_QUADS);

			opengl->glTexCoord2f(0.f, 1.f);
			opengl->glVertex3f(bottomLeft.x, bottomLeft.y, bottomLeft.z);

			opengl->glTexCoord2f(0.f, 0.f);
			opengl->glVertex3f(topLeft.x, topLeft.y, topLeft.z);

			opengl->glTexCoord2f(1.f, 0.f);
			opengl->glVertex3f(topRight.x, topRight.y, topRight.z);

			opengl->glTexCoord2f(1.f, 1.f);
			opengl->glVertex3f(bottomRight.x, bottomRight.y, bottomRight.z);

			opengl->glEnd();

			opengl->glDisable(GL_TEXTURE_2D);
		}
		else
		{
			opengl->glColor4f(colour.R * 0.5f, colour.G * 0.5f, colour.B * 0.5f, 1.0f);

			opengl->glBegin(GL_LINE_LOOP);
			opengl->glVertex3f(left.x, left.y, left.z);
			opengl->glVertex3f(top.x, top.y, top.z);
			opengl->glVertex3f(rightPoint.x, rightPoint.y, rightPoint.z);
			opengl->glVertex3f(bottom.x, bottom.y, bottom.z);
			opengl->glEnd();
		}
	}

	opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	opengl->glDisable(GL_BLEND);
	opengl->glEnable(GL_DEPTH_TEST);
	opengl->glEnable(GL_ALPHA_TEST);
	opengl->glEnable(GL_TEXTURE_2D);
	opengl->glDepthMask(GL_TRUE);
}

void BspWorldEntity::DrawHighlight(graphics::SceneContext& sc)
{
	auto* opengl = sc.OpenGLFunctions;

	const auto drawList = [this, opengl, &sc](const std::vector<bsp::WorldSurface>& surfaces)
	{
		for (const auto& surface : surfaces)
		{
			const bool isPickedFace = surface.FaceIndex == _highlightFace;

			const bool isSameBrush = _highlightFirstFace >= 0 && surface.FaceIndex >= _highlightFirstFace
				&& surface.FaceIndex < _highlightFirstFace + _highlightNumFaces;

			if (!isPickedFace && !isSameBrush)
			{
				continue;
			}

			if (isPickedFace)
			{
				opengl->glColor4f(1.0f, 0.45f, 0.0f, 0.65f);
			}
			else
			{
				opengl->glColor4f(0.25f, 0.65f, 1.0f, 0.25f);
			}

			DrawPolygon(sc, surface.Vertices, false);
		}
	};

	opengl->glDisable(GL_TEXTURE_2D);
	opengl->glDisable(GL_ALPHA_TEST);
	opengl->glEnable(GL_BLEND);
	opengl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	opengl->glDepthMask(GL_FALSE);
	opengl->glEnable(GL_POLYGON_OFFSET_FILL);
	opengl->glPolygonOffset(-1.0f, -1.0f);

	drawList(_world.Opaque);
	drawList(_world.Special);
	drawList(_world.Transparent);
	drawList(_world.Sky);

	opengl->glDisable(GL_POLYGON_OFFSET_FILL);
	opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	opengl->glDisable(GL_BLEND);
	opengl->glEnable(GL_ALPHA_TEST);
	opengl->glEnable(GL_TEXTURE_2D);
	opengl->glDepthMask(GL_TRUE);
}

void BspWorldEntity::DrawSprites(graphics::SceneContext& sc)
{
	auto* opengl = sc.OpenGLFunctions;

	// Sprites are 2D, so they are always drawn screen-aligned towards the viewer. The camera's
	// basis is X forward, Y left, Z up, hence the negation for the right axis.
	glm::vec3 right{1.f, 0.f, 0.f};
	glm::vec3 up{0.f, 0.f, 1.f};

	if (_camera)
	{
		right = -glm::normalize(_camera->GetRightVector());
		up = glm::normalize(_camera->GetUpVector());
	}
	else
	{
		// Fallback: take the axes out of the current modelview matrix (column-major).
		GLfloat modelView[16];
		opengl->glGetFloatv(GL_MODELVIEW_MATRIX, modelView);

		right = glm::normalize(glm::vec3{modelView[0], modelView[1], modelView[2]});
		up = glm::normalize(glm::vec3{modelView[4], modelView[5], modelView[6]});
	}

	opengl->glDisable(GL_ALPHA_TEST);
	opengl->glDisable(GL_CULL_FACE);
	opengl->glDepthMask(GL_FALSE);
	opengl->glEnable(GL_BLEND);

	// World time advances every frame; sprites play on it so they stay in sync with the scene.
	const auto* time = GetContext() ? GetContext()->Time : nullptr;

	const float now = time ? time->GetTime() : 0.f;

	for (const auto& sprite : _spriteTextures)
	{
		std::size_t frameIndex = 0;

		if (sprite.Frames.size() > 1 && sprite.TotalDuration > 0.f)
		{
			float remaining = std::fmod(now + sprite.Phase, sprite.TotalDuration);

			while (frameIndex + 1 < sprite.Durations.size() && remaining >= sprite.Durations[frameIndex])
			{
				remaining -= sprite.Durations[frameIndex];
				++frameIndex;
			}
		}

		opengl->glBlendFunc(GL_SRC_ALPHA, sprite.Additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);

		opengl->glBindTexture(GL_TEXTURE_2D, sprite.Frames[frameIndex]);

		const float halfWidth = static_cast<float>(sprite.Width) * sprite.Scale * 0.5f;
		const float halfHeight = static_cast<float>(sprite.Height) * sprite.Scale * 0.5f;

		const glm::vec3 horizontal = right * halfWidth;
		const glm::vec3 vertical = up * halfHeight;

		const glm::vec3 bottomLeft = sprite.Origin - horizontal - vertical;
		const glm::vec3 bottomRight = sprite.Origin + horizontal - vertical;
		const glm::vec3 topRight = sprite.Origin + horizontal + vertical;
		const glm::vec3 topLeft = sprite.Origin - horizontal + vertical;

		opengl->glBegin(GL_QUADS);

		opengl->glTexCoord2f(0.f, 1.f);
		opengl->glVertex3f(bottomLeft.x, bottomLeft.y, bottomLeft.z);

		opengl->glTexCoord2f(1.f, 1.f);
		opengl->glVertex3f(bottomRight.x, bottomRight.y, bottomRight.z);

		opengl->glTexCoord2f(1.f, 0.f);
		opengl->glVertex3f(topRight.x, topRight.y, topRight.z);

		opengl->glTexCoord2f(0.f, 0.f);
		opengl->glVertex3f(topLeft.x, topLeft.y, topLeft.z);

		opengl->glEnd();
	}

	opengl->glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	opengl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	opengl->glDisable(GL_BLEND);
	opengl->glDepthMask(GL_TRUE);
	opengl->glEnable(GL_ALPHA_TEST);
}

void BspWorldEntity::DrawPolygon(graphics::SceneContext& sc, const std::vector<bsp::WorldVertex>& vertices,
	bool lightmapCoordinates)
{
	if (vertices.size() < 3)
	{
		return;
	}

	auto* opengl = sc.OpenGLFunctions;

	// Centroid of the polygon; affine interpolation keeps texture and lightmap coordinates exact.
	bsp::WorldVertex centre;

	for (const auto& vertex : vertices)
	{
		centre.Position += vertex.Position;
		centre.TexCoord += vertex.TexCoord;
		centre.LightCoord += vertex.LightCoord;
	}

	const auto count = static_cast<float>(vertices.size());

	centre.Position /= count;
	centre.TexCoord /= count;
	centre.LightCoord /= count;

	const auto emitVertex = [opengl, lightmapCoordinates](const bsp::WorldVertex& vertex)
	{
		if (lightmapCoordinates)
		{
			opengl->glTexCoord2f(vertex.LightCoord.x, vertex.LightCoord.y);
		}
		else
		{
			opengl->glTexCoord2f(vertex.TexCoord.x, vertex.TexCoord.y);
		}

		opengl->glVertex3f(vertex.Position.x, vertex.Position.y, vertex.Position.z);
	};

	opengl->glBegin(GL_TRIANGLES);

	for (std::size_t i = 0; i < vertices.size(); ++i)
	{
		emitVertex(centre);
		emitVertex(vertices[i]);
		emitVertex(vertices[(i + 1) % vertices.size()]);
	}

	opengl->glEnd();
}

void BspWorldEntity::DrawTexturedSurfaces(graphics::SceneContext& sc,
	const std::vector<bsp::WorldSurface>& surfaces)
{
	auto* opengl = sc.OpenGLFunctions;

	for (const auto& surface : surfaces)
	{
		const GLuint textureId = FindTexture(surface.TextureName);

		if (!textureId)
		{
			continue;
		}

		opengl->glBindTexture(GL_TEXTURE_2D, textureId);

		DrawPolygon(sc, surface.Vertices, false);
	}
}

void BspWorldEntity::DrawLightmaps(graphics::SceneContext& sc)
{
	auto* opengl = sc.OpenGLFunctions;

	opengl->glBindTexture(GL_TEXTURE_2D, _lightmapTexture);

	// Additive lightmap pass: destination keeps the texture, the lightmap multiplies in.
	opengl->glDepthMask(GL_FALSE);
	opengl->glEnable(GL_BLEND);
	opengl->glBlendFunc(GL_DST_COLOR, GL_ZERO);

	const auto draw = [&](const std::vector<bsp::WorldSurface>& surfaces)
	{
		for (const auto& surface : surfaces)
		{
			if (surface.Fullbright || surface.Vertices.empty())
			{
				continue;
			}

			DrawPolygon(sc, surface.Vertices, true);
		}
	};

	draw(_world.Opaque);
	draw(_world.Transparent);

	opengl->glDisable(GL_BLEND);
	opengl->glDepthMask(GL_TRUE);
}
