#pragma once

#include <memory>
#include <unordered_map>
#include <string>
#include <vector>

#include <QWidget>

#include "application/Assets.hpp"

#include "formats/bsp/BspFile.hpp"
#include "formats/studiomodel/EditableStudioModel.hpp"
#include "formats/bsp/BspWorldBuilder.hpp"

#include "graphics/Palette.hpp"

#include "plugins/halflife/bsp/BspAssetProvider.hpp"

class AssetManager;
class BspWorldEntity;
class EntityContext;
class FileSystem;
class FreeLookCameraOperator;
class QLabel;
class QListWidget;
class QTableWidget;
class QTabWidget;
class QElapsedTimer;
class QPoint;
class QStackedLayout;
class QSplitter;
class QTimer;
class QTreeWidget;
class StudioModelSettings;

namespace graphics
{
class Scene;
}

namespace studiomdl
{
class StudioModelRenderer;
}

namespace bsp
{
/** @brief What a click in the 3D view selected. */
struct BspSelection
{
	bool Valid = false;
	int FaceIndex = -1;
	int ModelIndex = -1;
	std::string ClassName;
	std::string TextureName;
	std::string DisplayName;
	int TextureWidth = 0;
	int TextureHeight = 0;
	int Flags = 0;
	glm::vec3 Point{};
	float Distance = 0.f;
	std::vector<std::pair<std::string, std::string>> KeyValues;
};

/**
*\t@brief A GoldSrc BSP opened read-only: structure overview plus a 3D world viewer.
*\tThe viewer renders the map with the application's own OpenGL pipeline; textures and the
*\tlightmap atlas are uploaded through the shared TextureLoader, the palette comes from the
*\tuser's WAD3 files.
*/
class BspAsset final : public Asset
{
	Q_OBJECT

	friend class BspAssetProvider;

public:
	BspAsset(QString&& fileName, AssetManager* application, BspAssetProvider* provider, BspFile&& file,
		std::unique_ptr<FileSystem>&& fileSystem,
		studiomdl::StudioModelRenderer* studioModelRenderer,
		StudioModelSettings* studioModelSettings);

	~BspAsset();

	BspAsset(const BspAsset&) = delete;
	BspAsset& operator=(const BspAsset&) = delete;

	BspAssetProvider* GetProvider() const override { return _provider; }

	QWidget* GetEditWidget() override;

	void Save() override {}

	bool TryRefresh() override;

	bool CanTakeScreenshot() const override { return true; }

	void TakeScreenshot() override {}

	const BspFile& GetFile() const { return _file; }

	const BspWorld& GetWorld() const;

	graphics::Scene* GetScene() const { return _scene.get(); }

	BspWorldEntity* GetWorldEntity() const { return _worldEntity; }

	const std::string& GetPaletteSource() const { return _paletteSource; }

	/** @brief Palette resolved for the world textures; used for the texture thumbnails. */
	const graphics::RGBPalette& GetPalette() const { return _palette; }

	const std::vector<std::string>& GetWorldWarnings() const { return _worldWarnings; }

	AssetManager* GetApplication() const { return _application; }

	/**
	*\t@brief Moves the shared scene widget into this asset's viewer page and shows the world.
	*/
	void Activate();

	/**
	*\t@brief Releases the shared scene widget so another asset can use it.
	*/
	void Deactivate();

	/**
	*\t@brief Picks the brush or entity under the given view coordinates.
	*\t@param x,y Coordinates inside the 3D view.
	*\t@param width,height Size of the 3D view.
	*/
	void Pick(int x, int y, int width, int height);

	/** @brief What the last click selected. */
	const BspSelection& GetSelection() const { return _selection; }

	/** @brief Reduces the viewport FOV to the camera's vertical field of view. */
	float GetFieldOfView() const;

	/**
	*\t@brief Catches movement keys for the scene view, whichever of the two windows has focus.
	*/
	bool eventFilter(QObject* watched, QEvent* event) override;

	void SetViewFocus();

signals:
	/** @brief Emitted after a click changed the selection. */
	void SelectionChanged();

private:
	void BuildWorld();

	/**
	*\t@brief Loads and decodes the sprites the map's entities reference.
	*\t@param world World whose Sprites entries get filled in.
	*/
	void ResolveSprites(BspWorld& world);

	/**
	*\t@brief Resolves the studio models the map's entities reference and reads their header.
	*/
	void ResolveModels(BspWorld& world);

	/**
	*\t@brief Loads the editor icon sprite for every entity marker.
	*\tThe icons ship in sprites.pak as "sprites/<classname>.spr" (light, camera, trigger_*, ...).
	*/
	void ResolveMarkerIcons(BspWorld& world);

	void CameraFromStart();

	AssetManager* const _application;

	BspAssetProvider* const _provider;

	BspFile _file;

	std::unique_ptr<FileSystem> _fileSystem;

	std::unique_ptr<EntityContext> _entityContext;

	std::unique_ptr<graphics::Scene> _scene;

	BspWorldEntity* _worldEntity = nullptr;

	FreeLookCameraOperator* _cameraOperator = nullptr;

	/** @brief Drives continuous camera movement while this asset is active. */
	QTimer* _movementTimer = nullptr;

	QElapsedTimer* _frameTimer = nullptr;

	studiomdl::StudioModelRenderer* const _studioModelRenderer;

	StudioModelSettings* const _studioModelSettings;

	BspWorld _world;

	BspSelection _selection;

	/** @brief Decoded models, shared by all entities that reference the same file. */
	std::vector<std::unique_ptr<studiomdl::EditableStudioModel>> _studioModels;

	/** @brief Model file name to decoded model, for the sharing above. */
	std::unordered_map<std::string, studiomdl::EditableStudioModel*> _studioModelByName;

	/** @brief Mouse position of the last press, used to tell clicks from look-drags. */
	QPoint _pressPosition;

	graphics::RGBPalette _palette;

	std::string _paletteSource;

	std::vector<std::string> _worldWarnings;

	QWidget* _editWidget = nullptr;

	bool _isActive = false;
};

/**
*\t@brief Read-only view of a BSP: 3D viewer, overview, entity tree and texture list.
*/
class BspInfoWidget final : public QWidget
{
	Q_OBJECT

public:
	explicit BspInfoWidget(BspAsset* asset, QWidget* parent = nullptr);

	~BspInfoWidget();

	/**
	*\t@brief Rebuilds all views from the asset's current data.
	*/
	void Refresh();

	/**
	*\t@brief Page that hosts the shared 3D scene widget while this asset is active.
	*/
	QWidget* GetViewerPage() const { return _viewerPage; }

	/**
	*\t@brief Shows what the last click in the 3D view selected.
	*/
	void PopulateSelection();

	void AttachSceneWidget();

	void DetachSceneWidget();

private:
	void PopulateOverview();

	void PopulateEntities();

	void PopulateTextures();

	void PopulateSprites();

	void PopulateModels();

	BspAsset* const _asset;

	QTabWidget* _tabs{};

	QWidget* _viewerPage{};

	QStackedLayout* _viewerStack{};

	QWidget* _viewerPlaceholder{};

	QLabel* _viewerHint{};

	QLabel* _summaryLabel{};

	QTableWidget* _lumpTable{};

	QListWidget* _warningList{};

	QTreeWidget* _entityTree{};

	QTableWidget* _textureTable{};

	QTableWidget* _spriteTable{};

	QTableWidget* _modelTable{};

	QTreeWidget* _selectionTree{};

	QSplitter* _viewSplitter{};
};
}
