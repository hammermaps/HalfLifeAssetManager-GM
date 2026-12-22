#pragma once

#include <QWidget>

#include "application/AssetIO.hpp"
#include "application/Assets.hpp"

#include "formats/wad/WadArchive.hpp"

#include "plugins/halflife/wad/WadAssetProvider.hpp"

class AssetManager;

namespace wad
{
class WadAsset final : public Asset
{
	Q_OBJECT

	friend class WadAssetProvider;

public:
	WadAsset(QString&& fileName, AssetManager* application, WadAssetProvider* provider, WadArchive&& archive);

	~WadAsset();

	WadAsset(const WadAsset&) = delete;
	WadAsset& operator=(const WadAsset&) = delete;

	WadAssetProvider* GetProvider() const override { return _provider; }

	QWidget* GetEditWidget() override;

	void Save() override;

	bool TryRefresh() override;

	bool CanTakeScreenshot() const override { return false; }

	void TakeScreenshot() override {}

	WadArchive& GetArchive() { return _archive; }

	const WadArchive& GetArchive() const { return _archive; }

	AssetManager* GetApplication() const { return _application; }

	void AddUndoCommand(QUndoCommand* command)
	{
		GetUndoStack()->push(command);
	}

	/**
	*	@brief Pushes an undoable full-archive replacement.
	*/
	void ApplyArchiveChange(const QString& text, WadArchive&& newArchive);

	void NotifyArchiveChanged();

signals:
	void ArchiveChanged();

private:
	AssetManager* const _application;
	WadAssetProvider* const _provider;
	WadArchive _archive;
};
}
