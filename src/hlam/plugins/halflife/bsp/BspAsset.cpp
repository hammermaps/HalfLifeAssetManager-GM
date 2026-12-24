#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <map>
#include <array>
#include <cstdio>
#include <utility>

#include <QFormLayout>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedLayout>
#include <QHeaderView>
#include <QColor>
#include <QStringList>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QTimer>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QLabel>
#include <QListWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"
#include "entity/BaseEntity.hpp"
#include "entity/BspWorldEntity.hpp"
#include "graphics/IGraphicsContext.hpp"
#include "entity/EntityList.hpp"
#include "filesystem/FileSystem.hpp"
#include "formats/spr/SpriteConversion.hpp"
#include "formats/spr/SpriteIO.hpp"
#include "formats/studiomodel/StudioModelFileFormat.hpp"
#include "formats/studiomodel/StudioModelIO.hpp"
#include "formats/studiomodel/StudioModelUtils.hpp"
#include "graphics/Scene.hpp"
#include "graphics/Camera.hpp"
#include "graphics/SceneContext.hpp"
#include "settings/ApplicationSettings.hpp"
#include "plugins/halflife/studiomodel/settings/StudioModelSettings.hpp"
#include "ui/SceneWidget.hpp"
#include "ui/camera_operators/FreeLookCameraOperator.hpp"
#include "utility/IOUtils.hpp"

#include "plugins/halflife/bsp/BspAsset.hpp"
#include "plugins/halflife/bsp/BspAssetProvider.hpp"
#include "plugins/halflife/bsp/BspTextureResolver.hpp"

namespace bsp
{
namespace
{
QString ToQString(const std::string& text)
{
	return QString::fromStdString(text);
}

/**
*\t@brief Builds a thumbnail image for a miptex from its 8-bit mip data and the resolved palette.
*\tMasked textures get palette index 255 (the transparent index) as alpha 0.
*/
QImage CreateTextureThumbnail(const Texture& texture, const graphics::RGBPalette& palette, int maxSize)
{
	if (texture.Mip0.empty() || texture.Width == 0 || texture.Height == 0)
	{
		return {};
	}

	const auto width = static_cast<int>(texture.Width);
	const auto height = static_cast<int>(texture.Height);

	QImage image{width, height, QImage::Format_ARGB32};

	const bool masked = texture.IsMasked();

	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const auto index = static_cast<std::size_t>(texture.Mip0[static_cast<std::size_t>(y * width + x)]);

			const auto& color = palette[index];

			const int alpha = masked && index == graphics::RGBPalette::AlphaIndex ? 0 : 255;

			image.setPixel(x, y, qRgba(color.R, color.G, color.B, alpha));
		}
	}

	return image.scaled(maxSize, maxSize, Qt::KeepAspectRatio, Qt::FastTransformation);
}
}

BspAsset::BspAsset(QString&& fileName, AssetManager* application, BspAssetProvider* provider, BspFile&& file,
	std::unique_ptr<FileSystem>&& fileSystem,
	studiomdl::StudioModelRenderer* studioModelRenderer,
	StudioModelSettings* studioModelSettings)
	: Asset{std::move(fileName)}
	, _application{application}
	, _provider{provider}
	, _file{std::move(file)}
	, _fileSystem{std::move(fileSystem)}
	, _studioModelRenderer{studioModelRenderer}
	, _studioModelSettings{studioModelSettings}
{
	BuildWorld();
}

BspAsset::~BspAsset() = default;

void BspAsset::BuildWorld()
{
	auto palette = ResolveWorldPalette(_application, _fileSystem.get(), _file, GetFileName().toStdString());

	_palette = palette.Palette;

	_paletteSource = palette.Source;
	_worldWarnings = palette.Warnings;

	const auto textureWarnings = ResolveExternalTextures(_application, _fileSystem.get(), _file, GetFileName().toStdString());

	_worldWarnings.insert(_worldWarnings.end(), textureWarnings.begin(), textureWarnings.end());

	_world = bsp::BuildWorld(_file);

	ResolveSprites(_world);

	ResolveModels(_world);

	ResolveMarkerIcons(_world);

	{
		int loaded = 0;
		int failed = 0;

		for (const auto& model : _world.Models)
		{
			(model.StudioModel ? loaded : failed)++;
		}

		qDebug("BSP models: %d loaded, %d failed (of %zu references)", loaded, failed, _world.Models.size());
	}

	_worldWarnings.insert(_worldWarnings.end(), _world.Warnings.begin(), _world.Warnings.end());

	_entityContext = std::make_unique<EntityContext>(nullptr, _application->GetWorldTime(),
		_studioModelRenderer, _application->GetSoundSystem(), _application->GetApplicationSettings(),
		_studioModelSettings);

	_scene = std::make_unique<graphics::Scene>("Map", _entityContext.get());

	_worldEntity = _scene->GetEntityList()->Create<BspWorldEntity>(_entityContext.get(),
		std::move(_world), palette.Palette).get();

	const auto& world = GetWorld();

	qDebug("BSP world: faces %d, opaque %zu, water %zu, sky %zu, lightmap %dx%d, palette \"%s\"",
		static_cast<int>(_file.Faces.size()), world.Opaque.size(), world.Transparent.size(),
		world.Sky.size(), world.Lightmaps.Width, world.Lightmaps.Height, _paletteSource.c_str());

	if (!world.Special.empty())
	{
		std::map<std::string, int> byName;

		for (const auto& surface : world.Special)
		{
			++byName[surface.DisplayName];
		}

		QStringList names;

		for (const auto& [name, count] : byName)
		{
			names.push_back(QString{"%1 (%2)"}.arg(QString::fromStdString(name)).arg(count));
		}

		qDebug("BSP tool textures: %zu surfaces at %.0f %% opacity: %s", world.Special.size(),
			bsp::SpecialTextureAlpha * 100.f, qPrintable(names.join(QStringLiteral(", "))));
	}

	qDebug("BSP start: %.0f %.0f %.0f (pitch %.0f, yaw %.0f)",
		world.StartOrigin.x, world.StartOrigin.y, world.StartOrigin.z, world.StartPitch, world.StartYaw);

	_cameraOperator = new FreeLookCameraOperator{_application->GetApplicationSettings()};

	_scene->SetCurrentCamera(_cameraOperator);

	// Sprite billboards face this camera.
	_worldEntity->SetCamera(_cameraOperator->GetCamera());

	CameraFromStart();

	graphics::SceneContext sc{_application->GetOpenGLFunctions(), _application->GetTextureLoader()};

	auto context = _application->GetGraphicsContext();

	context->Begin();
	_scene->CreateDeviceObjects(sc);
	context->End();
}

void BspAsset::CameraFromStart()
{
	if (!_cameraOperator)
	{
		return;
	}

	auto* camera = _cameraOperator->GetCamera();

	// Entities use GoldSrc angles: pitch down is positive, yaw turns left; the camera wants
	// the opposite sign for pitch.
	camera->SetProperties(_world.StartOrigin, -_world.StartPitch, _world.StartYaw, 200.0f);

	// Debug: HLAM_BSP_START="x y z [pitch yaw]" overrides the start view for screenshots.
	if (const char* override = std::getenv("HLAM_BSP_START"); override && *override)
	{
		float x = 0.f, y = 0.f, z = 0.f, pitch = 0.f, yaw = 0.f;

		if (std::sscanf(override, "%f %f %f %f %f", &x, &y, &z, &pitch, &yaw) >= 3)
		{
			camera->SetProperties({x, y, z}, pitch, yaw, 200.f);
		}
	}
}

void BspAsset::ResolveMarkerIcons(BspWorld& world)
{
	if (world.Markers.empty() || !_fileSystem)
	{
		return;
	}

	std::map<std::string, std::pair<bool, int>> cache;

	for (auto& marker : world.Markers)
	{
		if (marker.ClassName.empty())
		{
			continue;
		}

		const auto path = "sprites/" + marker.ClassName + ".spr";

		const auto cached = cache.find(path);

		if (cached != cache.end() && !cached->second.first)
		{
			continue;
		}

		auto handle = _fileSystem->TryOpen(path, true);

		if (!handle)
		{
			cache[path] = {false, 0};
			continue;
		}

		try
		{
			const auto document = spr::LoadSpriteDocument(path, handle.get());

			const auto* frame = document.Entries.empty() ? nullptr : document.Entries.front().GetFrame(0);

			if (!frame || !frame->HasValidPixelLayout())
			{
				cache[path] = {false, 0};
				continue;
			}

			const auto image = spr::DecodeSpriteFrameToQImage(document, *frame).convertToFormat(
				QImage::Format_RGBA8888);

			if (image.isNull())
			{
				cache[path] = {false, 0};
				continue;
			}

			marker.IconWidth = image.width();
			marker.IconHeight = image.height();
			marker.IconRgba.resize(static_cast<std::size_t>(image.width()) * image.height() * 4);

			std::memcpy(marker.IconRgba.data(), image.constBits(), marker.IconRgba.size());

			marker.HasIcon = true;

			cache[path] = {true, marker.IconWidth};
		}
		catch (const std::exception&)
		{
			cache[path] = {false, 0};
		}
	}
}

void BspAsset::ResolveModels(BspWorld& world)
{
	if (world.Models.empty() || !_fileSystem)
	{
		for (auto& model : world.Models)
		{
			if (!model.Found)
			{
				model.Error = _fileSystem ? "Not resolved" : "No file system available";
			}
		}

		return;
	}

	for (auto& model : world.Models)
	{
		auto handle = _fileSystem->TryOpen(model.Name, true);

		if (!handle)
		{
			model.Error = "File not found";
			continue;
		}

		std::fseek(handle.get(), 0, SEEK_END);
		model.FileSize = static_cast<std::size_t>(std::ftell(handle.get()));
		std::fseek(handle.get(), 0, SEEK_SET);

		studiohdr_t header{};

		// "IDST" as a little-endian integer, the identifier every studio model starts with.
		constexpr int StudioModelId = ('T' << 24) | ('S' << 16) | ('D' << 8) | 'I';

		if (std::fread(&header, sizeof(header), 1, handle.get()) != 1 || header.id != StudioModelId)
		{
			model.Error = "Not a studio model";
			continue;
		}

		model.HeaderName = std::string{header.name, strnlen(header.name, sizeof(header.name))};
		model.Bones = header.numbones;
		model.Sequences = header.numseq;
		model.BodyParts = header.numbodyparts;
		model.Found = true;

		// Share one decoded model between all entities that use the same file.
		const auto cached = _studioModelByName.find(model.Name);

		if (cached != _studioModelByName.end())
		{
			model.StudioModel = cached->second;
			continue;
		}

		std::fseek(handle.get(), 0, SEEK_SET);

		try
		{
			auto loaded = studiomdl::LoadStudioModel(std::filesystem::u8path(model.Name), handle.get(), *_fileSystem);

			auto editable = std::make_unique<studiomdl::EditableStudioModel>(studiomdl::ConvertToEditable(*loaded));

			model.StudioModel = editable.get();

			_studioModelByName.emplace(model.Name, editable.get());

			_studioModels.push_back(std::move(editable));
		}
		catch (const std::exception& exception)
		{
			model.Error = exception.what();
			model.Found = false;

			qDebug("BSP model load failed for \"%s\": %s", model.Name.c_str(), exception.what());

			continue;
		}
	}
}

void BspAsset::ResolveSprites(BspWorld& world)
{
	if (world.Sprites.empty())
	{
		return;
	}

	if (!_fileSystem)
	{
		for (auto& sprite : world.Sprites)
		{
			sprite.Error = "No file system available";
		}

		return;
	}

	for (auto& sprite : world.Sprites)
	{
		auto handle = _fileSystem->TryOpen(sprite.Name, true);

		if (!handle)
		{
			// Entity keys sometimes only name the file, without the sprites/ folder.
			const auto slash = sprite.Name.find_last_of("/\\");

			if (slash != std::string::npos)
			{
				handle = _fileSystem->TryOpen("sprites/" + sprite.Name.substr(slash + 1), true);
			}
		}

		if (!handle)
		{
			sprite.Error = "File not found";
			continue;
		}

		try
		{
			const auto document = spr::LoadSpriteDocument(sprite.Name, handle.get());

			sprite.Additive = document.Format == spr::TextureFormat::Additive;
			sprite.RandomPhase = document.Sync == spr::SyncType::Random;

			for (const auto& entry : document.Entries)
			{
				const auto frameCount = entry.GetFrameCount();

				for (std::size_t index = 0; index < frameCount; ++index)
				{
					const auto* frame = entry.GetFrame(index);

					if (!frame || !frame->HasValidPixelLayout())
					{
						continue;
					}

					const auto image = spr::DecodeSpriteFrameToQImage(document, *frame).convertToFormat(
						QImage::Format_RGBA8888);

					if (image.isNull())
					{
						continue;
					}

					WorldSpriteFrame decoded;
					decoded.Width = image.width();
					decoded.Height = image.height();
					decoded.Duration = sprite.Framerate > 0.f ? 1.f / sprite.Framerate
						: entry.GetFrameDuration(index);
					decoded.Rgba.resize(static_cast<std::size_t>(decoded.Width) * decoded.Height * 4);

					std::memcpy(decoded.Rgba.data(), image.constBits(), decoded.Rgba.size());

					sprite.Frames.push_back(std::move(decoded));
				}
			}

			if (sprite.Frames.empty())
			{
				sprite.Error = "No usable frame";
				continue;
			}

			sprite.Loaded = true;
		}
		catch (const std::exception& exception)
		{
			sprite.Error = exception.what();
		}
	}
}

const bsp::BspWorld& BspAsset::GetWorld() const
{
	// The world data lives in the render entity; keep a fallback for the pre-build state.
	return _worldEntity ? _worldEntity->GetWorld() : _world;
}

QWidget* BspAsset::GetEditWidget()
{
	if (!_editWidget)
	{
		_editWidget = new BspInfoWidget{this};

		connect(this, &BspAsset::SelectionChanged, this, [this]
			{
				if (auto* widget = qobject_cast<BspInfoWidget*>(_editWidget); widget)
				{
					widget->PopulateSelection();
				}
			});
	}

	if (_isActive)
	{
		Activate();
	}

	return _editWidget;
}

bool BspAsset::TryRefresh()
{
	std::unique_ptr<FILE, decltype(&::fclose)> file{
		utf8_exclusive_read_fopen(GetFileName().toStdString().c_str(), true), &::fclose};

	if (!file)
	{
		return false;
	}

	try
	{
		_file = LoadBspFileWithGeometry(GetFileName().toStdString(), file.get());
	}
	catch (const std::exception&)
	{
		return false;
	}

	BuildWorld();

	if (auto* widget = qobject_cast<BspInfoWidget*>(_editWidget); widget)
	{
		widget->Refresh();
	}

	return true;
}

void BspAsset::Activate()
{
	_isActive = true;

	auto* sceneWidget = _application->GetSceneWidget();

	sceneWidget->SetScene(_scene.get());

	if (auto* widget = qobject_cast<BspInfoWidget*>(_editWidget); widget)
	{
		widget->AttachSceneWidget();
	}

	connect(sceneWidget, &SceneWidget::MouseEvent, this, [this, sceneWidget](QMouseEvent* event)
		{
			if (event->type() == QEvent::MouseButtonPress)
			{
				SetViewFocus();
				_pressPosition = event->pos();
			}
			else if (event->type() == QEvent::MouseButtonRelease && event->button() == Qt::LeftButton
				&& (_pressPosition - event->pos()).manhattanLength() <= 4)
			{
				// A click without dragging selects what is under the cursor.
				Pick(event->pos().x(), event->pos().y(), sceneWidget->width(), sceneWidget->height());
			}

			if (_cameraOperator)
			{
				_cameraOperator->MouseEvent(*event);
			}
		}, Qt::UniqueConnection);

	if (auto* container = sceneWidget->GetContainer(); container)
	{
		container->installEventFilter(this);
	}

	sceneWidget->installEventFilter(this);

	connect(sceneWidget, &SceneWidget::KeyEvent, this, [this](QKeyEvent* event)
		{
			if (_cameraOperator)
			{
				_cameraOperator->KeyEvent(*event);
			}
		}, Qt::UniqueConnection);

	SetViewFocus();

	if (!_movementTimer)
	{
		_frameTimer = new QElapsedTimer;
		_frameTimer->start();

		_movementTimer = new QTimer{this};
		_movementTimer->setInterval(16);

		connect(_movementTimer, &QTimer::timeout, this, [this]
			{
				if (_cameraOperator && _frameTimer)
				{
					_cameraOperator->Update(static_cast<float>(_frameTimer->restart()) / 1000.f);
				}
			});
	}

	_movementTimer->start();
}

float BspAsset::GetFieldOfView() const
{
	if (!_cameraOperator)
	{
		return 65.f;
	}

	return _cameraOperator->GetCamera()->GetFieldOfView();
}

void BspAsset::Pick(int x, int y, int width, int height)
{
	_selection = BspSelection{};

	if (!_cameraOperator || width <= 0 || height <= 0)
	{
		return;
	}

	const auto* camera = _cameraOperator->GetCamera();

	// Build the view ray from the camera basis: X forward, Y left, Z up.
	const glm::vec3 forward = glm::normalize(camera->GetForwardVector());
	const glm::vec3 right = -glm::normalize(camera->GetRightVector());
	const glm::vec3 up = glm::normalize(camera->GetUpVector());

	const float aspect = static_cast<float>(width) / static_cast<float>(height);
	const float halfHeight = std::tan(glm::radians(GetFieldOfView()) * 0.5f);

	const float ndcX = (2.f * static_cast<float>(x) / static_cast<float>(width) - 1.f) * halfHeight * aspect;
	const float ndcY = (1.f - 2.f * static_cast<float>(y) / static_cast<float>(height)) * halfHeight;

	const glm::vec3 direction = glm::normalize(forward + right * ndcX + up * ndcY);

	bsp::WorldPick pick;

	const bool hit = bsp::RayCastWorld(GetWorld(), camera->GetOrigin(), direction, pick);

	if (!hit)
	{
		if (_worldEntity)
		{
			_worldEntity->SetSelection(-1, -1, 0);
		}

		emit SelectionChanged();
		return;
	}

	_selection.Valid = true;
	_selection.FaceIndex = pick.FaceIndex;
	_selection.Distance = pick.Distance;
	_selection.Point = pick.Point;

	// Clicking an entity icon selects the entity itself; there is no face to highlight.
	if (pick.MarkerIndex >= 0 && static_cast<std::size_t>(pick.MarkerIndex) < GetWorld().Markers.size())
	{
		const auto& marker = GetWorld().Markers[static_cast<std::size_t>(pick.MarkerIndex)];

		_selection.ClassName = marker.ClassName;
		_selection.KeyValues = marker.KeyValues;

		if (_worldEntity)
		{
			_worldEntity->SetSelection(-1, -1, 0);
		}

		emit SelectionChanged();
		return;
	}

	// Face details: texture and flags through the texinfo.
	if (pick.TexInfoIndex >= 0 && static_cast<std::size_t>(pick.TexInfoIndex) < _file.TexInfos.size())
	{
		const auto& texInfo = _file.TexInfos[static_cast<std::size_t>(pick.TexInfoIndex)];

		_selection.Flags = texInfo.Flags;

		if (texInfo.MipTexture >= 0 && static_cast<std::size_t>(texInfo.MipTexture) < _file.Textures.size())
		{
			const auto& texture = _file.Textures[static_cast<std::size_t>(texInfo.MipTexture)];

			_selection.TextureName = texture.Name;
			_selection.TextureWidth = static_cast<int>(texture.Width);
			_selection.TextureHeight = static_cast<int>(texture.Height);
		}
	}

	// Brush entities own consecutive face ranges; model 0 is the world itself.
	for (std::size_t modelIndex = 0; modelIndex < _file.Models.size(); ++modelIndex)
	{
		const auto& model = _file.Models[modelIndex];

		const auto firstFace = static_cast<std::size_t>(std::max(0, model.FirstFace));
		const auto lastFace = firstFace + static_cast<std::size_t>(std::max(0, model.NumFaces));

		if (static_cast<std::size_t>(pick.FaceIndex) >= firstFace && static_cast<std::size_t>(pick.FaceIndex) < lastFace)
		{
			_selection.ModelIndex = static_cast<int>(modelIndex);
			break;
		}
	}

	if (_selection.ModelIndex > 0)
	{
		const auto modelName = std::string{"*"} + std::to_string(_selection.ModelIndex);

		for (const auto& entity : _file.Entities)
		{
			const auto* value = entity.FindValue("model");

			if (value && *value == modelName)
			{
				_selection.ClassName = std::string{entity.GetClassName()};
				_selection.KeyValues = entity.KeyValues;
				break;
			}
		}
	}
	else if (const auto* worldspawn = _file.FindFirstEntity("worldspawn"); worldspawn)
	{
		_selection.ClassName = std::string{worldspawn->GetClassName()};
		_selection.KeyValues = worldspawn->KeyValues;
	}

	// Colour feedback in the view: picked face plus the brush it belongs to.
	if (_worldEntity)
	{
		int firstFace = -1;
		int numFaces = 0;

		if (_selection.ModelIndex >= 0 && static_cast<std::size_t>(_selection.ModelIndex) < _file.Models.size())
		{
			const auto& model = _file.Models[static_cast<std::size_t>(_selection.ModelIndex)];

			firstFace = model.FirstFace;
			numFaces = model.NumFaces;
		}

		_worldEntity->SetSelection(_selection.FaceIndex, firstFace, numFaces);
	}

	emit SelectionChanged();
}

void BspAsset::SetViewFocus()
{
	auto* sceneWidget = _application->GetSceneWidget();

	auto* container = sceneWidget->GetContainer();

	if (!container)
	{
		return;
	}

	// The OpenGL window and its container are separate objects; either of them can end up
	// holding the keyboard focus, so both are watched.
	container->setFocusPolicy(Qt::StrongFocus);
	container->setFocus(Qt::MouseFocusReason);
}

bool BspAsset::eventFilter(QObject* watched, QEvent* event)
{
	if (!_isActive || !_cameraOperator)
	{
		return Asset::eventFilter(watched, event);
	}

	if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
	{
		return Asset::eventFilter(watched, event);
	}

	auto* keyEvent = static_cast<QKeyEvent*>(event);

	switch (keyEvent->key())
	{
	case Qt::Key_W:
	case Qt::Key_A:
	case Qt::Key_S:
	case Qt::Key_D:
	case Qt::Key_Q:
	case Qt::Key_E:
	case Qt::Key_Space:
	case Qt::Key_Control:
	case Qt::Key_Shift:
		break;
	default:
		return Asset::eventFilter(watched, event);
	}

	QKeyEvent forwarded{keyEvent->type(), keyEvent->key(), keyEvent->modifiers(), keyEvent->text(),
		keyEvent->isAutoRepeat(), keyEvent->count()};

	_cameraOperator->KeyEvent(forwarded);

	return true;
}

void BspAsset::Deactivate()
{
	_isActive = false;

	auto* sceneWidget = _application->GetSceneWidget();

	sceneWidget->disconnect(this);

	if (auto* container = sceneWidget->GetContainer(); container)
	{
		container->removeEventFilter(this);
	}

	sceneWidget->removeEventFilter(this);

	if (_movementTimer)
	{
		_movementTimer->stop();
	}


	if (auto* widget = qobject_cast<BspInfoWidget*>(_editWidget); widget)
	{
		widget->DetachSceneWidget();
	}
}

BspInfoWidget::BspInfoWidget(BspAsset* asset, QWidget* parent)
	: QWidget{parent}
	, _asset{asset}
{
	_tabs = new QTabWidget{this};

	// Viewer first: the shared scene widget is reparented into this page while the asset is active.
	{
		_viewerPage = new QWidget{_tabs};

		// A stacked layout sizes the shared OpenGL window container to the full page, which a
		// plain box layout does not do for a window container. The hint sits below the view.
		auto* viewerLayout = new QVBoxLayout{_viewerPage};
		viewerLayout->setContentsMargins(0, 0, 0, 0);
		viewerLayout->setSpacing(0);

		// Left: the shared OpenGL view. Right: what the last click selected.
		auto* splitter = new QSplitter{Qt::Horizontal, _viewerPage};

		auto* viewHost = new QWidget{splitter};

		_viewerStack = new QStackedLayout{viewHost};
		_viewerStack->setContentsMargins(0, 0, 0, 0);

		_selectionTree = new QTreeWidget{splitter};
		_selectionTree->setColumnCount(2);
		_selectionTree->setHeaderLabels({QStringLiteral("Property"), QStringLiteral("Value")});
		_selectionTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_selectionTree->setRootIsDecorated(true);
		_selectionTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
		_selectionTree->setMinimumWidth(220);

		splitter->addWidget(viewHost);
		splitter->addWidget(_selectionTree);
		splitter->setStretchFactor(0, 1);
		splitter->setStretchFactor(1, 0);

		viewerLayout->addWidget(splitter, 1);

		_viewSplitter = splitter;

		auto* note = new QLabel{QStringLiteral("The 3D view is created when this asset becomes active."),
			viewHost};
		note->setAlignment(Qt::AlignCenter);

		_viewerPlaceholder = note;
		_viewerStack->addWidget(note);

		_viewerHint = new QLabel{QStringLiteral(
			"Left mouse: look   Shift + left mouse: pan   Right mouse: forward/back   "
			"W/A/S/D: move   Ctrl/Space and Q/E: down/up   Shift: faster"), _viewerPage};
		_viewerHint->setAlignment(Qt::AlignCenter);
		_viewerHint->setWordWrap(true);

		viewerLayout->addWidget(_viewerHint, 0);

		_tabs->addTab(_viewerPage, QStringLiteral("Viewer"));
	}

	{
		auto* page = new QWidget{_tabs};

		_summaryLabel = new QLabel{page};
		_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		_summaryLabel->setWordWrap(true);

		_lumpTable = new QTableWidget{page};
		_lumpTable->setColumnCount(4);
		_lumpTable->setHorizontalHeaderLabels(
			{QStringLiteral("Lump"), QStringLiteral("Offset"), QStringLiteral("Size"), QStringLiteral("Entries")});
		_lumpTable->verticalHeader()->setVisible(false);
		_lumpTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_lumpTable->setSelectionBehavior(QAbstractItemView::SelectRows);

		_warningList = new QListWidget{page};

		auto* layout = new QVBoxLayout{page};
		layout->addWidget(_summaryLabel);
		layout->addWidget(_lumpTable, 1);

		auto* warningsLabel = new QLabel{QStringLiteral("Warnings"), page};
		layout->addWidget(warningsLabel);
		layout->addWidget(_warningList, 1);

		_tabs->addTab(page, QStringLiteral("Overview"));
	}

	{
		auto* page = new QWidget{_tabs};

		_spriteTable = new QTableWidget{page};
		_spriteTable->setColumnCount(5);
		_spriteTable->setHorizontalHeaderLabels({QStringLiteral("Preview"), QStringLiteral("Sprite"),
			QStringLiteral("Size"), QStringLiteral("Frames"), QStringLiteral("Status")});
		_spriteTable->verticalHeader()->setVisible(false);
		_spriteTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_spriteTable->setSelectionBehavior(QAbstractItemView::SelectRows);
		_spriteTable->setIconSize(QSize(64, 64));
		_spriteTable->verticalHeader()->setDefaultSectionSize(70);

		auto* note = new QLabel{QStringLiteral(
			"Sprites referenced by entity models (env_sprite, cycler_sprite, items, ...). "
			"Frame 0 is drawn as a billboard in the viewer and uses the file's own palette."), page};
		note->setWordWrap(true);

		auto* layout = new QVBoxLayout{page};
		layout->addWidget(_spriteTable, 1);
		layout->addWidget(note);

		_tabs->addTab(page, QStringLiteral("Sprites"));
	}

	{
		auto* page = new QWidget{_tabs};

		_modelTable = new QTableWidget{page};
		_modelTable->setColumnCount(6);
		_modelTable->setHorizontalHeaderLabels({QStringLiteral("Model"), QStringLiteral("Class"),
			QStringLiteral("Header name"), QStringLiteral("Bones"), QStringLiteral("Sequences"),
			QStringLiteral("Status")});
		_modelTable->verticalHeader()->setVisible(false);
		_modelTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_modelTable->setSelectionBehavior(QAbstractItemView::SelectRows);

		auto* note = new QLabel{QStringLiteral(
			"Studio models (.mdl) referenced by entities: monsters, items, props. The header values "
			"are read straight from the file; the models are not rendered yet, the icons in the 3D "
			"view mark their positions."), page};
		note->setWordWrap(true);

		auto* layout = new QVBoxLayout{page};
		layout->addWidget(_modelTable, 1);
		layout->addWidget(note);

		_tabs->addTab(page, QStringLiteral("Models"));
	}

	{
		_entityTree = new QTreeWidget{_tabs};
		_entityTree->setColumnCount(2);
		_entityTree->setHeaderLabels({QStringLiteral("Key"), QStringLiteral("Value")});
		_entityTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_entityTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);

		_tabs->addTab(_entityTree, QStringLiteral("Entities"));
	}

	{
		auto* page = new QWidget{_tabs};

		_textureTable = new QTableWidget{page};
		_textureTable->setColumnCount(5);
		_textureTable->setHorizontalHeaderLabels({QStringLiteral("Preview"), QStringLiteral("Name"),
			QStringLiteral("Size"), QStringLiteral("Mips"), QStringLiteral("Masked")});
		_textureTable->verticalHeader()->setVisible(false);
		_textureTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_textureTable->setSelectionBehavior(QAbstractItemView::SelectRows);
		_textureTable->setIconSize(QSize(64, 64));
		_textureTable->verticalHeader()->setDefaultSectionSize(70);

		auto* note = new QLabel{QStringLiteral(
			"Thumbnails are rebuilt from the mip level 0 of each miptex and its embedded palette, "
			"the same way the engine samples world textures. Decompiling the map "
			"(Tools > Half-Life Map > Decompile Map...) writes the textures to a separate "
			"_generated.wad."), page};
		note->setWordWrap(true);

		auto* layout = new QVBoxLayout{page};
		layout->addWidget(_textureTable, 1);
		layout->addWidget(note);

		_tabs->addTab(page, QStringLiteral("Textures"));
	}

	auto* layout = new QVBoxLayout{this};
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(_tabs);

	Refresh();
}

BspInfoWidget::~BspInfoWidget() = default;

void BspInfoWidget::AttachSceneWidget()
{
	auto* sceneWidget = _asset->GetApplication()->GetSceneWidget();

	auto* container = sceneWidget->GetContainer();

	if (!container)
	{
		return;
	}

	container->setMinimumSize(1, 1);
	container->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	if (_viewerStack->indexOf(container) == -1)
	{
		_viewerStack->addWidget(container);
	}

	_viewerStack->setCurrentWidget(container);

	container->resize(_viewerPage->size());
	container->show();
	container->setFocus();
}

void BspInfoWidget::DetachSceneWidget()
{
	auto* sceneWidget = _asset->GetApplication()->GetSceneWidget();

	auto* container = sceneWidget->GetContainer();

	if (!container)
	{
		return;
	}

	_viewerStack->setCurrentWidget(_viewerPlaceholder);
	_viewerStack->removeWidget(container);

	container->hide();
}

void BspInfoWidget::Refresh()
{
	PopulateOverview();
	PopulateEntities();
	PopulateTextures();
	PopulateSprites();
	PopulateModels();
}

void BspInfoWidget::PopulateOverview()
{
	const auto& file = _asset->GetFile();

	const auto& world = _asset->GetWorld();

	_summaryLabel->setText(QString{
		"Version: %1%2\n"
		"Entities: %3    Textures: %4    Models: %5\n"
		"Faces: %6    Nodes: %7    Leaves: %8    Clip nodes: %9\n"
		"Planes: %10    Vertices: %11    Edges: %12    Surf edges: %13\n"
		"Surfaces drawn: %14 opaque, %15 liquid, %16 sky, %19 tool    Sprites: %21    Models: %22    Atlas: %17 x %18\n"
		"Palette: %20"}
		.arg(file.Version)
		.arg(file.IsAlphaVersion() ? QStringLiteral(" (Half-Life Alpha)") : QString{})
		.arg(file.Entities.size())
		.arg(file.Textures.size())
		.arg(file.Models.size())
		.arg(file.FaceCount)
		.arg(file.NodeCount)
		.arg(file.LeafCount)
		.arg(file.ClipNodeCount)
		.arg(file.PlaneCount)
		.arg(file.VertexCount)
		.arg(file.EdgeCount)
		.arg(file.SurfEdgeCount)
		.arg(world.Opaque.size())
		.arg(world.Transparent.size())
		.arg(world.Sky.size())
		.arg(world.Lightmaps.Width)
		.arg(world.Lightmaps.Height)
		.arg(world.Special.size())
		.arg(world.Sprites.size())
		.arg(world.Models.size())
		.arg(ToQString(_asset->GetPaletteSource())));

	// The engine hides tool brushes completely; the viewer keeps them faintly visible.
	_summaryLabel->setText(_summaryLabel->text()
		+ QStringLiteral("\nTool textures (AAATRIGGER, ORIGIN, CLIP, ...): drawn at %1 % opacity.")
			.arg(static_cast<int>(bsp::SpecialTextureAlpha * 100.f)));

	_lumpTable->setRowCount(HeaderLumpCount);

	for (int i = 0; i < HeaderLumpCount; ++i)
	{
		const auto index = static_cast<LumpIndex>(i);
		const auto& lump = file.Lumps[static_cast<std::size_t>(i)];

		QString entries;

		switch (index)
		{
		case LumpIndex::Entities: entries = QString::number(file.Entities.size()); break;
		case LumpIndex::Planes: entries = QString::number(file.PlaneCount); break;
		case LumpIndex::Textures: entries = QString::number(file.Textures.size()); break;
		case LumpIndex::Vertexes: entries = QString::number(file.VertexCount); break;
		case LumpIndex::Nodes: entries = QString::number(file.NodeCount); break;
		case LumpIndex::TexInfo: entries = QString::number(file.TexInfoCount); break;
		case LumpIndex::Faces: entries = QString::number(file.FaceCount); break;
		case LumpIndex::ClipNodes: entries = QString::number(file.ClipNodeCount); break;
		case LumpIndex::Leaves: entries = QString::number(file.LeafCount); break;
		case LumpIndex::MarkSurfaces: entries = QString::number(file.MarkSurfaceCount); break;
		case LumpIndex::Edges: entries = QString::number(file.EdgeCount); break;
		case LumpIndex::SurfEdges: entries = QString::number(file.SurfEdgeCount); break;
		case LumpIndex::Models: entries = QString::number(file.Models.size()); break;
		default: break;
		}

		_lumpTable->setItem(i, 0, new QTableWidgetItem{GetLumpDisplayName(index)});
		_lumpTable->setItem(i, 1, new QTableWidgetItem{QString::number(lump.FileOffset)});
		_lumpTable->setItem(i, 2, new QTableWidgetItem{QString::number(lump.FileLength)});
		_lumpTable->setItem(i, 3, new QTableWidgetItem{entries});
	}

	_lumpTable->resizeColumnsToContents();

	_warningList->clear();

	for (const auto& warning : file.Warnings)
	{
		_warningList->addItem(ToQString(warning));
	}

	for (const auto& warning : _asset->GetWorldWarnings())
	{
		_warningList->addItem(ToQString(warning));
	}

	if (_warningList->count() == 0)
	{
		_warningList->addItem(QStringLiteral("No problems found."));
	}
}

void BspInfoWidget::PopulateEntities()
{
	const auto& file = _asset->GetFile();

	_entityTree->clear();

	int index = 0;

	for (const auto& entity : file.Entities)
	{
		const auto className = entity.GetClassName();

		auto* item = new QTreeWidgetItem{_entityTree};

		item->setText(0, QString{"%1: %2"}.arg(index).arg(
			className.empty() ? QStringLiteral("<no classname>") : ToQString(std::string{className})));
		item->setText(1, QString{"%1 keys"}.arg(entity.KeyValues.size()));

		for (const auto& [key, value] : entity.KeyValues)
		{
			auto* child = new QTreeWidgetItem{item};

			child->setText(0, ToQString(key));
			child->setText(1, ToQString(value));
		}

		++index;
	}

	if (file.Entities.empty())
	{
		new QTreeWidgetItem{_entityTree, {QStringLiteral("The map has no entities")}};
	}
}

void BspInfoWidget::PopulateSelection()
{
	const auto& selection = _asset->GetSelection();

	_selectionTree->clear();

	auto* root = new QTreeWidgetItem{_selectionTree};

	if (!selection.Valid)
	{
		root->setText(0, QStringLiteral("Nothing selected"));
		root->setText(1, QStringLiteral("Click a brush or entity in the 3D view."));
		return;
	}

	root->setText(0, selection.ClassName.empty() ? QStringLiteral("World brush") : ToQString(selection.ClassName));
	root->setText(1, QString{"face %1, model %2"}.arg(selection.FaceIndex).arg(selection.ModelIndex));

	auto addRow = [](QTreeWidgetItem* parent, const QString& name, const QString& value)
	{
		new QTreeWidgetItem{parent, {name, value}};
	};

	if (selection.FaceIndex < 0)
	{
		auto* entityOnly = new QTreeWidgetItem{root,
			{QStringLiteral("Position"), QString{"%1 %2 %3"}.arg(selection.Point.x, 0, 'f', 0)
				.arg(selection.Point.y, 0, 'f', 0).arg(selection.Point.z, 0, 'f', 0)}};

		entityOnly->setExpanded(true);

		for (const auto& [key, value] : selection.KeyValues)
		{
			addRow(root, ToQString(key), ToQString(value));
		}

		root->setExpanded(true);
		return;
	}

	auto* faceItem = new QTreeWidgetItem{root, {QStringLiteral("Face")}};

	addRow(faceItem, QStringLiteral("Texture"), ToQString(selection.TextureName));

	if (selection.TextureWidth > 0)
	{
		addRow(faceItem, QStringLiteral("Texture size"),
			QString{"%1 x %2"}.arg(selection.TextureWidth).arg(selection.TextureHeight));
	}

	addRow(faceItem, QStringLiteral("Texinfo flags"), QString::number(selection.Flags));
	addRow(faceItem, QStringLiteral("Face index"), QString::number(selection.FaceIndex));
	addRow(faceItem, QStringLiteral("Model index"), QString::number(selection.ModelIndex));
	addRow(faceItem, QStringLiteral("Distance"), QString::number(selection.Distance, 'f', 1));
	addRow(faceItem, QStringLiteral("Point"), QString{"%1 %2 %3"}
		.arg(selection.Point.x, 0, 'f', 0)
		.arg(selection.Point.y, 0, 'f', 0)
		.arg(selection.Point.z, 0, 'f', 0));

	if (!selection.KeyValues.empty())
	{
		auto* entityItem = new QTreeWidgetItem{root, {QStringLiteral("Entity")}};

		for (const auto& [key, value] : selection.KeyValues)
		{
			addRow(entityItem, ToQString(key), ToQString(value));
		}
	}

	root->setExpanded(true);
	faceItem->setExpanded(true);
}

void BspInfoWidget::PopulateModels()
{
	const auto& models = _asset->GetWorld().Models;

	_modelTable->setRowCount(static_cast<int>(models.size()));

	for (int i = 0; i < static_cast<int>(models.size()); ++i)
	{
		const auto& model = models[static_cast<std::size_t>(i)];

		_modelTable->setItem(i, 0, new QTableWidgetItem{ToQString(model.Name)});
		_modelTable->setItem(i, 1, new QTableWidgetItem{ToQString(model.ClassName)});
		_modelTable->setItem(i, 2, new QTableWidgetItem{ToQString(model.HeaderName)});
		_modelTable->setItem(i, 3, new QTableWidgetItem{model.Found ? QString::number(model.Bones) : QString{}});
		_modelTable->setItem(i, 4, new QTableWidgetItem{model.Found ? QString::number(model.Sequences) : QString{}});
		_modelTable->setItem(i, 5, new QTableWidgetItem{model.Found
			? QString{"%1 KB, %2 body parts"}.arg(model.FileSize / 1024).arg(model.BodyParts)
			: ToQString(model.Error)});
	}

	_modelTable->resizeColumnsToContents();
}

void BspInfoWidget::PopulateSprites()
{
	const auto& sprites = _asset->GetWorld().Sprites;

	_spriteTable->setRowCount(static_cast<int>(sprites.size()));

	for (int i = 0; i < static_cast<int>(sprites.size()); ++i)
	{
		const auto& sprite = sprites[static_cast<std::size_t>(i)];

		auto* previewItem = new QTableWidgetItem;

		if (sprite.Loaded && !sprite.Frames.empty())
		{
			const auto& frame = sprite.Frames.front();

			const QImage image{reinterpret_cast<const uchar*>(frame.Rgba.data()), frame.Width, frame.Height,
				frame.Width * 4, QImage::Format_RGBA8888};

			previewItem->setIcon(QIcon{QPixmap::fromImage(
				image.scaled(64, 64, Qt::KeepAspectRatio, Qt::FastTransformation))});
		}

		_spriteTable->setItem(i, 0, previewItem);
		_spriteTable->setItem(i, 1, new QTableWidgetItem{ToQString(sprite.Name)});
		_spriteTable->setItem(i, 2, new QTableWidgetItem{sprite.Loaded
			? QString{"%1 x %2"}.arg(sprite.Frames.front().Width).arg(sprite.Frames.front().Height) : QString{}});
		_spriteTable->setItem(i, 3, new QTableWidgetItem{sprite.Loaded
			? QString::number(sprite.Frames.size()) : QString{}});
		_spriteTable->setItem(i, 4, new QTableWidgetItem{sprite.Loaded
			? (sprite.Additive ? QStringLiteral("loaded (additive)") : QStringLiteral("loaded"))
			: ToQString(sprite.Error)});
	}

	_spriteTable->resizeColumnsToContents();
	_spriteTable->setColumnWidth(0, 72);
}

void BspInfoWidget::PopulateTextures()
{
	const auto& file = _asset->GetFile();

	const auto& palette = _asset->GetPalette();

	_textureTable->setRowCount(static_cast<int>(file.Textures.size()));

	for (int i = 0; i < static_cast<int>(file.Textures.size()); ++i)
	{
		const auto& texture = file.Textures[static_cast<std::size_t>(i)];

		auto* previewItem = new QTableWidgetItem;

		// The miptex palette is authoritative; the shared palette is only a fallback.
		const auto& texturePalette = texture.HasPalette ? texture.Palette : palette;

		if (const auto thumbnail = CreateTextureThumbnail(texture, texturePalette, 64); !thumbnail.isNull())
		{
			previewItem->setIcon(QIcon{QPixmap::fromImage(thumbnail)});
		}

		_textureTable->setItem(i, 0, previewItem);

		_textureTable->setItem(i, 1, new QTableWidgetItem{
			texture.IsUsed() ? ToQString(texture.Name) : QString{"<unused slot %1>"}.arg(i)});
		_textureTable->setItem(i, 2, new QTableWidgetItem{
			texture.IsUsed() ? QString{"%1 x %2"}.arg(texture.Width).arg(texture.Height) : QString{}});
		_textureTable->setItem(i, 3, new QTableWidgetItem{
			texture.HasData() ? QString::number(texture.MipCount)
				: texture.External ? ToQString(texture.ExternalSource.empty() ? "WAD (not found)" : texture.ExternalSource)
				: QString{}});
		_textureTable->setItem(i, 4, new QTableWidgetItem{
			texture.IsMasked() ? QStringLiteral("yes") : QString{}});
	}

	_textureTable->resizeColumnsToContents();
	_textureTable->setColumnWidth(0, 72);
}
}
