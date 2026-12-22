#pragma once

#include <QWidget>

#include "application/Assets.hpp"

#include "formats/bsp/BspFile.hpp"

#include "plugins/halflife/bsp/BspAssetProvider.hpp"

class AssetManager;
class QLabel;
class QListWidget;
class QTableWidget;
class QTabWidget;
class QTreeWidget;

namespace bsp
{
/**
*\t@brief A GoldSrc BSP opened read-only for inspection.
*\tEditing map geometry is out of scope: the map is decompiled to a .map file by the
*\tseparate map decompiler program.
*/
class BspAsset final : public Asset
{
	Q_OBJECT

	friend class BspAssetProvider;

public:
	BspAsset(QString&& fileName, AssetManager* application, BspAssetProvider* provider, BspFile&& file);

	~BspAsset();

	BspAsset(const BspAsset&) = delete;
	BspAsset& operator=(const BspAsset&) = delete;

	BspAssetProvider* GetProvider() const override { return _provider; }

	QWidget* GetEditWidget() override;

	void Save() override {}

	bool TryRefresh() override;

	bool CanTakeScreenshot() const override { return false; }

	void TakeScreenshot() override {}

	const BspFile& GetFile() const { return _file; }

	AssetManager* GetApplication() const { return _application; }

private:
	AssetManager* const _application;

	BspAssetProvider* const _provider;

	BspFile _file;

	QWidget* _editWidget{};
};

/**
*\t@brief Read-only view of a BSP: overview, entity tree and texture list.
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

private:
	void PopulateOverview();

	void PopulateEntities();

	void PopulateTextures();

	BspAsset* const _asset;

	QTabWidget* _tabs{};

	QLabel* _summaryLabel{};

	QTableWidget* _lumpTable{};

	QListWidget* _warningList{};

	QTreeWidget* _entityTree{};

	QTableWidget* _textureTable{};
};
}
