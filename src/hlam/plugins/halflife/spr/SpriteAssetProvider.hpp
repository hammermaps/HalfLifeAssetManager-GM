#pragma once

#include <memory>

#include <QPointer>

#include "application/Assets.hpp"

class AssetManager;
class QAction;
class QMenu;

namespace spr
{
class SpriteAsset;
class SpriteEditWidget;

class SpriteAssetProvider final : public AssetProvider
{
	Q_OBJECT

public:
	explicit SpriteAssetProvider(AssetManager* application);
	~SpriteAssetProvider();

	QString GetProviderName() const override { return "Sprite"; }

	QStringList GetFileTypes() const override { return {QStringLiteral("spr")}; }

	QString GetPreferredFileType() const override { return QStringLiteral("spr"); }

	ProviderFeatures GetFeatures() const override
	{
		return ProviderFeature::AssetLoading | ProviderFeature::AssetSaving;
	}

	void Shutdown() override {}

	void Tick() override {}

	QMenu* CreateToolMenu() override;

	void PopulateAssetMenu(QMenu* menu) override;

	bool CanLoad(const QString& fileName, FILE* file) const override;

	AssetLoadData Load(const QString& fileName, FILE* file) override;

	bool IsCandidateForLoading(const QString& fileName, FILE* file) const override;

	SpriteEditWidget* GetEditWidget();

	SpriteAsset* GetDummyAsset() const { return _dummyAsset.get(); }

	SpriteAsset* GetCurrentAsset() const { return _currentAsset; }

private slots:
	void OnActiveAssetChanged(Asset* asset);
	void OnNewSpriteFromImages();
	void OnNewSpriteFromFolder();

private:
	void CreateNewSpriteFromFiles(const QStringList& files);

	AssetManager* const _application;
	const std::unique_ptr<SpriteAsset> _dummyAsset;

	QPointer<QMenu> _toolMenu;
	QPointer<QAction> _newFromImagesAction;
	QPointer<QAction> _newFromFolderAction;

	QPointer<SpriteEditWidget> _editWidget;

	SpriteAsset* _currentAsset{};
};
}
