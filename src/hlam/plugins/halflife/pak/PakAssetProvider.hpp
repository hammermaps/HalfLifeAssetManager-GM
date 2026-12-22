#pragma once

#include <memory>

#include <QPointer>

#include "application/Assets.hpp"

class AssetManager;
class QAction;
class QMenu;

namespace pak
{
class PakAsset;
class PakEditWidget;

class PakAssetProvider final : public AssetProvider
{
	Q_OBJECT

public:
	explicit PakAssetProvider(AssetManager* application);
	~PakAssetProvider();

	QString GetProviderName() const override { return "PAK / PXPK"; }

	QStringList GetFileTypes() const override { return {QStringLiteral("pak"), QStringLiteral("pxpak")}; }

	QString GetPreferredFileType() const override { return QStringLiteral("pak"); }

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

	PakEditWidget* GetEditWidget();

	PakAsset* GetDummyAsset() const { return _dummyAsset.get(); }

	PakAsset* GetCurrentAsset() const { return _currentAsset; }

private slots:
	void OnActiveAssetChanged(Asset* asset);
	void OnNewPak();
	void OnNewExtendedPak();

private:
	void CreateEmptyPak(bool extended);

	AssetManager* const _application;
	const std::unique_ptr<PakAsset> _dummyAsset;

	QPointer<QMenu> _toolMenu;
	QPointer<QAction> _newPakAction;
	QPointer<QAction> _newExtendedPakAction;

	QPointer<PakEditWidget> _editWidget;

	PakAsset* _currentAsset{};
};
}
