#include <filesystem>
#include <utility>

#include <QMessageBox>
#include <QUndoCommand>

#include "application/AssetIO.hpp"
#include "application/AssetManager.hpp"
#include "formats/wad/WadIO.hpp"
#include "plugins/halflife/wad/WadAsset.hpp"
#include "plugins/halflife/wad/WadAssetProvider.hpp"
#include "plugins/halflife/wad/ui/WadEditWidget.hpp"
#include "ui/MainWindow.hpp"
#include "utility/IOUtils.hpp"

namespace wad
{
namespace
{
class WadArchiveChangeCommand final : public QUndoCommand
{
public:
	WadArchiveChangeCommand(WadAsset* asset, const QString& text, WadArchive&& oldArchive, WadArchive&& newArchive)
		: _asset(asset)
		, _oldArchive(std::move(oldArchive))
		, _newArchive(std::move(newArchive))
	{
		setText(text);
	}

	void undo() override
	{
		_asset->GetArchive() = _oldArchive;
		_asset->NotifyArchiveChanged();
	}

	void redo() override
	{
		_asset->GetArchive() = _newArchive;
		_asset->NotifyArchiveChanged();
	}

private:
	WadAsset* const _asset;
	WadArchive _oldArchive;
	WadArchive _newArchive;
};
}

WadAsset::WadAsset(QString&& fileName, AssetManager* application, WadAssetProvider* provider, WadArchive&& archive)
	: Asset(std::move(fileName))
	, _application(application)
	, _provider(provider)
	, _archive(std::move(archive))
{
}

WadAsset::~WadAsset() = default;

QWidget* WadAsset::GetEditWidget()
{
	return _provider->GetEditWidget();
}

void WadAsset::Save()
{
	for (const auto& lump : _archive.Lumps)
	{
		if (!lump.Texture && lump.RawData.empty() && !lump.Error.empty())
		{
			throw AssetException("Unable to save WAD: one or more invalid entries cannot be preserved. Remove them first.");
		}
	}

	const auto warnings = CollectWadSaveWarnings(_archive);

	if (!warnings.empty())
	{
		QString message = "The WAD contains the following issues:\n\n";

		for (const auto& warning : warnings)
		{
			message += QString::fromStdString(warning);
			message += '\n';
		}

		message += "\nSave anyway?";

		const auto result = QMessageBox::warning(
			_application->GetMainWindow(), "Save WAD", message,
			QMessageBox::StandardButton::Yes | QMessageBox::StandardButton::Cancel,
			QMessageBox::StandardButton::Cancel);

		if (result != QMessageBox::StandardButton::Yes)
		{
			return;
		}
	}

	const auto filePath = std::filesystem::u8path(GetFileName().toStdString());

	SaveWadArchive(filePath, _archive);

	GetUndoStack()->setClean();
}

bool WadAsset::TryRefresh()
{
	try
	{
		const auto filePathString = GetFileName().toStdString();
		FilePtr file{utf8_exclusive_read_fopen(filePathString.c_str(), true)};

		if (!file)
		{
			throw AssetException("Could not open asset: file no longer exists or is currently opened by another program");
		}

		auto newArchive = LoadWadArchive(std::filesystem::u8path(filePathString), file.get());

		_archive = std::move(newArchive);
		GetUndoStack()->clear();
		emit ArchiveChanged();

		return true;
	}
	catch (const AssetException& e)
	{
		QMessageBox::critical(nullptr, "Error",
			QString{"An error occurred while reloading the WAD \"%1\":\n%2"}.arg(GetFileName()).arg(e.what()));
		return false;
	}
}

void WadAsset::ApplyArchiveChange(const QString& text, WadArchive&& newArchive)
{
	WadArchive oldArchive = _archive;
	AddUndoCommand(new WadArchiveChangeCommand(this, text, std::move(oldArchive), std::move(newArchive)));
}

void WadAsset::NotifyArchiveChanged()
{
	emit ArchiveChanged();
}
}
