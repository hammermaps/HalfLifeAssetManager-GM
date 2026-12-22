#include <filesystem>

#include <fmt/std.h>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>

#include "application/AssetManager.hpp"
#include "application/AssetList.hpp"

#include "formats/wad/WadIO.hpp"

#include "plugins/halflife/wad/WadAsset.hpp"
#include "plugins/halflife/wad/WadAssetProvider.hpp"
#include "plugins/halflife/wad/ui/WadEditWidget.hpp"

#include "ui/MainWindow.hpp"

namespace wad
{
WadAssetProvider::WadAssetProvider(AssetManager* application)
	: AssetProvider(application)
	, _application(application)
	, _dummyAsset(std::make_unique<WadAsset>("", _application, this, WadArchive{}))
{
	_currentAsset = GetDummyAsset();

	connect(_application->GetAssets(), &AssetList::ActiveAssetChanged,
		this, &WadAssetProvider::OnActiveAssetChanged);

	CreateToolMenu();
}

WadAssetProvider::~WadAssetProvider()
{
	delete _editWidget;
}

QMenu* WadAssetProvider::CreateToolMenu()
{
	if (!_toolMenu)
	{
		_toolMenu = new QMenu("WAD3");

		_newWadAction = _toolMenu->addAction("New WAD...", this, &WadAssetProvider::OnNewWad);
	}

	return _toolMenu;
}

void WadAssetProvider::PopulateAssetMenu(QMenu* menu)
{
	menu->addAction("Import Images...", [this]() { GetEditWidget()->ImportImages(); });
	menu->addAction("Import Folder...", [this]() { GetEditWidget()->ImportFolder(); });
	menu->addSeparator();
	menu->addAction("Export Selected Textures...", [this]() { GetEditWidget()->ExportSelectedTextures(); });
	menu->addAction("Export All Textures...", [this]() { GetEditWidget()->ExportAllTextures(); });
	menu->addSeparator();
	menu->addAction("New WAD...", this, &WadAssetProvider::OnNewWad);
}

bool WadAssetProvider::CanLoad(const QString& fileName, FILE* file) const
{
	return IsWadFile(file);
}

AssetLoadData WadAssetProvider::Load(const QString& fileName, FILE* file)
{
	const auto filePath = std::filesystem::u8path(fileName.toStdString());

	auto archive = LoadWadArchive(filePath, file);

	if (!archive.Warnings.empty())
	{
		_application->GetLogger()->warn("WAD \"{}\" loaded with {} issue(s):",
			fileName.toStdString(), archive.Warnings.size());

		for (const auto& warning : archive.Warnings)
		{
			_application->GetLogger()->warn("  {}", warning);
		}
	}

	auto asset = std::make_unique<WadAsset>(QString{fileName}, _application, this, std::move(archive));

	return asset;
}

bool WadAssetProvider::IsCandidateForLoading(const QString& fileName, FILE* file) const
{
	return IsWad3File(file);
}

WadEditWidget* WadAssetProvider::GetEditWidget()
{
	if (!_editWidget)
	{
		_editWidget = new WadEditWidget(_application, this);
		_editWidget->SetAsset(GetCurrentAsset());
	}

	return _editWidget;
}

void WadAssetProvider::OnActiveAssetChanged(Asset* asset)
{
	_currentAsset = asset && asset->GetProvider() == this ? static_cast<WadAsset*>(asset) : GetDummyAsset();

	if (_editWidget)
	{
		_editWidget->SetAsset(_currentAsset);
	}
}

void WadAssetProvider::OnNewWad()
{
	QString fileName = QFileDialog::getSaveFileName(
		_application->GetMainWindow(), "New WAD3 Archive", {},
		"WAD3 Files (*.wad);;All Files (*.*)");

	if (fileName.isEmpty())
	{
		return;
	}

	if (QFileInfo{fileName}.suffix().isEmpty())
	{
		fileName += ".wad";
	}

	try
	{
		CreateEmptyWadArchive(std::filesystem::u8path(fileName.toStdString()));
	}
	catch (const AssetException& e)
	{
		QMessageBox::critical(_application->GetMainWindow(), "Error", e.what());
		return;
	}

	_application->LoadFile(fileName);
}
}
