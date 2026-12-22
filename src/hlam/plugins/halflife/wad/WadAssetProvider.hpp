#pragma once

#include <memory>

#include <QPointer>

#include "application/Assets.hpp"

class AssetManager;
class QAction;
class QMenu;

namespace wad
{
class WadAsset;
class WadEditWidget;

class WadAssetProvider final : public AssetProvider
{
	Q_OBJECT

public:
	explicit WadAssetProvider(AssetManager* application);
	~WadAssetProvider();

	QString GetProviderName() const override { return "WAD3"; }

	QStringList GetFileTypes() const override { return {QStringLiteral("wad")}; }

	QString GetPreferredFileType() const override { return QStringLiteral("wad"); }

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

	WadEditWidget* GetEditWidget();

	WadAsset* GetDummyAsset() const { return _dummyAsset.get(); }

	WadAsset* GetCurrentAsset() const { return _currentAsset; }

private slots:
	void OnActiveAssetChanged(Asset* asset);

	void OnNewWad();

private:
	AssetManager* const _application;
	const std::unique_ptr<WadAsset> _dummyAsset;

	QPointer<QMenu> _toolMenu;
	QPointer<QAction> _newWadAction;

	QPointer<WadEditWidget> _editWidget;

	WadAsset* _currentAsset{};
};
}
