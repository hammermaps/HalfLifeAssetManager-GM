#pragma once

#include <memory>

#include <QString>
#include <QStringList>

#include <QPointer>

#include "application/Assets.hpp"

class AssetManager;
class MapDecompilerJob;
class MapDecompilerSettings;
class QAction;
class QMenu;
class StudioModelSettings;

namespace studiomdl
{
class StudioModelRenderer;
}

namespace bsp
{
class BspAsset;

/**
*\t@brief Opens GoldSrc BSP files (version 29 alpha and 30) for inspection and hands
*\tthe map to the bundled map decompiler.
*\tThis is the single entry point for decompiling: the tool menu works on any file or a
*\twhole folder, the asset menu on the map that is currently open.
*/
class BspAssetProvider final : public AssetProvider
{
	Q_OBJECT

public:
	BspAssetProvider(AssetManager* application, const std::shared_ptr<MapDecompilerSettings>& settings,
		studiomdl::StudioModelRenderer* studioModelRenderer,
		StudioModelSettings* studioModelSettings);

	~BspAssetProvider();

	QString GetProviderName() const override { return QStringLiteral("Half-Life Map"); }

	QStringList GetFileTypes() const override { return {QStringLiteral("bsp")}; }

	QString GetPreferredFileType() const override { return QStringLiteral("bsp"); }

	ProviderFeatures GetFeatures() const override { return ProviderFeature::AssetLoading; }

	void Shutdown() override {}

	QMenu* CreateToolMenu() override;

	void PopulateAssetMenu(QMenu* menu) override;

	bool CanLoad(const QString& fileName, FILE* file) const override;

	AssetLoadData Load(const QString& fileName, FILE* file) override;

	bool IsCandidateForLoading(const QString& fileName, FILE* file) const override;

	BspAsset* GetCurrentAsset() const;

private slots:
	void OnActiveAssetChanged(Asset* asset);

	void OnDecompileMap();

	void OnDecompileMapsInFolder();

	void OnCancelDecompilation();

	void OnBatchJobFinished(bool success, const QString& mapFileName, const QString& wadFileName,
		const QString& errorMessage);

private:
	void StartNextBatchFile();

	AssetManager* const _application;

	const std::shared_ptr<MapDecompilerSettings> _settings;

	studiomdl::StudioModelRenderer* const _studioModelRenderer;

	StudioModelSettings* const _studioModelSettings;

	QPointer<BspAsset> _currentAsset;

	QPointer<QMenu> _toolMenu;

	QPointer<QAction> _decompileMapAction;

	QPointer<QAction> _cancelAction;

	MapDecompilerJob* _batchJob{};

	QStringList _batchFiles;

	int _batchIndex{0};

	int _batchSucceeded{0};

	int _batchFailed{0};
};
}
