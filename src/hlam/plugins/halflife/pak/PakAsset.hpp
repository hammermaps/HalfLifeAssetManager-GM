#pragma once

#include <QWidget>

#include "application/AssetIO.hpp"
#include "application/Assets.hpp"

#include "formats/pak/PakArchive.hpp"

#include "plugins/halflife/pak/PakAssetProvider.hpp"

class AssetManager;

namespace pak
{
class PakAsset final : public Asset
{
	Q_OBJECT

	friend class PakAssetProvider;

public:
	PakAsset(QString&& fileName, AssetManager* application, PakAssetProvider* provider, PakArchive&& archive);

	~PakAsset();

	PakAsset(const PakAsset&) = delete;
	PakAsset& operator=(const PakAsset&) = delete;

	PakAssetProvider* GetProvider() const override { return _provider; }

	QWidget* GetEditWidget() override;

	void Save() override;

	bool TryRefresh() override;

	bool CanTakeScreenshot() const override { return false; }

	void TakeScreenshot() override {}

	PakArchive& GetArchive() { return _archive; }

	const PakArchive& GetArchive() const { return _archive; }

	AssetManager* GetApplication() const { return _application; }

	void SetSaveOptions(const PakSaveOptions& options) { _saveOptions = options; }

	const PakSaveOptions& GetSaveOptions() const { return _saveOptions; }

	void AddUndoCommand(QUndoCommand* command)
	{
		GetUndoStack()->push(command);
	}

	void ApplyArchiveChange(const QString& text, PakArchive&& newArchive);

	void NotifyArchiveChanged();

signals:
	void ArchiveChanged();

private:
	AssetManager* const _application;
	PakAssetProvider* const _provider;
	PakArchive _archive;
	PakSaveOptions _saveOptions;
};
}
