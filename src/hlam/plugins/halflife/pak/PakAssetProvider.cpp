#include <filesystem>

#include <fmt/std.h>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>

#include "application/AssetManager.hpp"
#include "application/AssetList.hpp"

#include "formats/pak/PakIO.hpp"

#include "plugins/halflife/pak/PakAsset.hpp"
#include "plugins/halflife/pak/PakAssetProvider.hpp"
#include "plugins/halflife/pak/ui/PakEditWidget.hpp"

#include "ui/MainWindow.hpp"

namespace pak
{
PakAssetProvider::PakAssetProvider(AssetManager* application)
	: AssetProvider(application)
	, _application(application)
	, _dummyAsset(std::make_unique<PakAsset>("", _application, this, PakArchive{}))
{
	_currentAsset = GetDummyAsset();

	connect(_application->GetAssets(), &AssetList::ActiveAssetChanged,
		this, &PakAssetProvider::OnActiveAssetChanged);

	CreateToolMenu();
}

PakAssetProvider::~PakAssetProvider()
{
	delete _editWidget;
}

QMenu* PakAssetProvider::CreateToolMenu()
{
	if (!_toolMenu)
	{
		_toolMenu = new QMenu("PAK");

		_toolMenu->addAction("Mounted Packages...", [this]() { GetEditWidget()->ManageMountedArchives(); });
		_toolMenu->addSeparator();

		_newPakAction = _toolMenu->addAction("New PAK...", this, &PakAssetProvider::OnNewPak);
		_newExtendedPakAction = _toolMenu->addAction("New Extended PXPK...", this, &PakAssetProvider::OnNewExtendedPak);
	}

	return _toolMenu;
}

void PakAssetProvider::PopulateAssetMenu(QMenu* menu)
{
	menu->addAction("Import Files...", [this]() { GetEditWidget()->ImportFiles(); });
	menu->addAction("Import Folder...", [this]() { GetEditWidget()->ImportFolder(); });
	menu->addSeparator();
	menu->addAction("Extract Selected...", [this]() { GetEditWidget()->ExtractSelected(); });
	menu->addAction("Extract All...", [this]() { GetEditWidget()->ExtractAll(); });
	menu->addSeparator();
	menu->addAction("Replace Entry...", [this]() { GetEditWidget()->ReplaceSelected(); });
	menu->addAction("Rename Entry...", [this]() { GetEditWidget()->RenameSelected(); });
	menu->addAction("Move Entry...", [this]() { GetEditWidget()->MoveSelected(); });
	menu->addAction("Delete Entry", [this]() { GetEditWidget()->DeleteSelected(); });
	menu->addAction("Open in HLAM", [this]() { GetEditWidget()->OpenSelected(); });
	menu->addSeparator();
	menu->addAction("Mount in Game Search Path", [this]() { GetEditWidget()->ToggleMountCurrentArchive(); });
	menu->addAction("Mounted Packages...", [this]() { GetEditWidget()->ManageMountedArchives(); });
	menu->addSeparator();
	menu->addAction("New PAK...", this, &PakAssetProvider::OnNewPak);
	menu->addAction("New Extended PXPK...", this, &PakAssetProvider::OnNewExtendedPak);
}

bool PakAssetProvider::CanLoad(const QString& fileName, FILE* file) const
{
	return IsPakFile(file);
}

AssetLoadData PakAssetProvider::Load(const QString& fileName, FILE* file)
{
	const auto filePath = std::filesystem::u8path(fileName.toStdString());
	auto archive = LoadPakArchive(filePath, file);
	auto asset = std::make_unique<PakAsset>(QString{fileName}, _application, this, std::move(archive));
	return asset;
}

bool PakAssetProvider::IsCandidateForLoading(const QString& fileName, FILE* file) const
{
	return IsPakFile(file);
}

PakEditWidget* PakAssetProvider::GetEditWidget()
{
	if (!_editWidget)
	{
		_editWidget = new PakEditWidget(_application, this);
		_editWidget->SetAsset(GetCurrentAsset());
	}

	return _editWidget;
}

void PakAssetProvider::OnActiveAssetChanged(Asset* asset)
{
	_currentAsset = asset && asset->GetProvider() == this ? static_cast<PakAsset*>(asset) : GetDummyAsset();

	if (_editWidget)
	{
		_editWidget->SetAsset(_currentAsset);
	}
}

void PakAssetProvider::OnNewPak()
{
	CreateEmptyPak(false);
}

void PakAssetProvider::OnNewExtendedPak()
{
	CreateEmptyPak(true);
}

void PakAssetProvider::CreateEmptyPak(bool extended)
{
	QString fileName = QFileDialog::getSaveFileName(
		_application->GetMainWindow(),
		extended ? "New Extended PXPK Archive" : "New PAK Archive", {},
		extended ? "PrimeXT Packages (*.pxpak);;All Files (*.*)" : "Quake PAK Files (*.pak);;All Files (*.*)");

	if (fileName.isEmpty())
	{
		return;
	}

	const QString extension = extended ? QStringLiteral(".pxpak") : QStringLiteral(".pak");
	if (QFileInfo{fileName}.suffix().isEmpty())
	{
		fileName += extension;
	}

	try
	{
		CreateEmptyPakArchive(std::filesystem::u8path(fileName.toStdString()),
			extended ? PakFormat::PrimeXtPak : PakFormat::QuakePak);
	}
	catch (const AssetException& e)
	{
		QMessageBox::critical(_application->GetMainWindow(), "Error", e.what());
		return;
	}

	_application->LoadFile(fileName);
}
}
