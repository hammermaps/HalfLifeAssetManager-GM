#include <filesystem>
#include <utility>

#include <QMessageBox>
#include <QUndoCommand>

#include "application/AssetIO.hpp"
#include "application/AssetManager.hpp"
#include "formats/pak/PakIO.hpp"
#include "plugins/halflife/pak/PakAsset.hpp"
#include "plugins/halflife/pak/PakAssetProvider.hpp"
#include "plugins/halflife/pak/ui/PakEditWidget.hpp"
#include "settings/GameConfigurationsSettings.hpp"
#include "ui/MainWindow.hpp"
#include "utility/IOUtils.hpp"

namespace pak
{
namespace
{
class PakArchiveChangeCommand final : public QUndoCommand
{
public:
	PakArchiveChangeCommand(PakAsset* asset, const QString& text, PakArchive&& oldArchive, PakArchive&& newArchive)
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
	PakAsset* const _asset;
	PakArchive _oldArchive;
	PakArchive _newArchive;
};
}

PakAsset::PakAsset(QString&& fileName, AssetManager* application, PakAssetProvider* provider, PakArchive&& archive)
	: Asset(std::move(fileName))
	, _application(application)
	, _provider(provider)
	, _archive(std::move(archive))
	, _saveOptions{}
{
	_saveOptions.CompressEntries = _archive.Format == PakFormat::PrimeXtPak;

	// Keep the method of an existing package
	for (const auto& entry : _archive.Entries)
	{
		if (entry.OriginalCompression == Compression::Lz4)
		{
			_saveOptions.Method = Compression::Lz4;
			break;
		}
	}
}

PakAsset::~PakAsset() = default;

QWidget* PakAsset::GetEditWidget()
{
	return _provider->GetEditWidget();
}

void PakAsset::Save()
{
	const auto filePath = std::filesystem::u8path(GetFileName().toStdString());
	SavePakArchive(filePath, _archive, _saveOptions);
	GetUndoStack()->setClean();

	if (auto* gameConfigurations = _application->GetGameConfigurations(); gameConfigurations)
	{
		gameConfigurations->NotifyFileSystemsChanged();
	}
}

bool PakAsset::TryRefresh()
{
	try
	{
		const auto filePathString = GetFileName().toStdString();
		FilePtr file{utf8_exclusive_read_fopen(filePathString.c_str(), true)};

		if (!file)
		{
			throw AssetException("Could not open asset: file no longer exists or is currently opened by another program");
		}

		auto newArchive = LoadPakArchive(std::filesystem::u8path(filePathString), file.get());

		_archive = std::move(newArchive);
		GetUndoStack()->clear();
		emit ArchiveChanged();

		if (auto* gameConfigurations = _application->GetGameConfigurations(); gameConfigurations)
		{
			gameConfigurations->NotifyFileSystemsChanged();
		}

		return true;
	}
	catch (const AssetException& e)
	{
		QMessageBox::critical(nullptr, "Error",
			QString{"An error occurred while reloading the package \"%1\":\n%2"}.arg(GetFileName()).arg(e.what()));
		return false;
	}
}

void PakAsset::ApplyArchiveChange(const QString& text, PakArchive&& newArchive)
{
	PakArchive oldArchive = _archive;
	AddUndoCommand(new PakArchiveChangeCommand(this, text, std::move(oldArchive), std::move(newArchive)));
}

void PakAsset::NotifyArchiveChanged()
{
	emit ArchiveChanged();
}
}
