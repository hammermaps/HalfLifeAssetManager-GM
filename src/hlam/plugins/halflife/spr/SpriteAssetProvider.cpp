#include <algorithm>
#include <filesystem>
#include <vector>

#include <fmt/std.h>
#include <QCollator>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QMenu>
#include <QMessageBox>

#include "application/AssetManager.hpp"
#include "application/AssetList.hpp"

#include "formats/spr/SpriteConversion.hpp"
#include "formats/spr/SpriteIO.hpp"

#include "plugins/halflife/spr/SpriteAsset.hpp"
#include "plugins/halflife/spr/SpriteAssetProvider.hpp"
#include "plugins/halflife/spr/ui/SpriteEditWidget.hpp"

#include "ui/MainWindow.hpp"

namespace spr
{
namespace
{
std::vector<QImage> LoadImages(const QStringList& files, QStringList* failed = nullptr)
{
	std::vector<QImage> images;

	for (const auto& fileName : files)
	{
		QImage image{fileName};
		if (image.isNull())
		{
			if (failed)
			{
				failed->append(fileName);
			}
			continue;
		}

		images.push_back(std::move(image));
	}

	return images;
}
}

SpriteAssetProvider::SpriteAssetProvider(AssetManager* application)
	: AssetProvider(application)
	, _application(application)
	, _dummyAsset(std::make_unique<SpriteAsset>("", _application, this, SpriteDocument{}))
{
	_currentAsset = GetDummyAsset();

	connect(_application->GetAssets(), &AssetList::ActiveAssetChanged,
		this, &SpriteAssetProvider::OnActiveAssetChanged);

	CreateToolMenu();
}

SpriteAssetProvider::~SpriteAssetProvider()
{
	delete _editWidget;
}

QMenu* SpriteAssetProvider::CreateToolMenu()
{
	if (!_toolMenu)
	{
		_toolMenu = new QMenu("Sprite");

		_newFromImagesAction = _toolMenu->addAction("New Sprite from Images...", this, &SpriteAssetProvider::OnNewSpriteFromImages);
		_newFromFolderAction = _toolMenu->addAction("New Sprite from Folder...", this, &SpriteAssetProvider::OnNewSpriteFromFolder);
	}

	return _toolMenu;
}

void SpriteAssetProvider::PopulateAssetMenu(QMenu* menu)
{
	menu->addAction("Import Images...", [this]() { GetEditWidget()->ImportImages(); });
	menu->addAction("Import Folder...", [this]() { GetEditWidget()->ImportFolder(); });
	menu->addSeparator();
	menu->addAction("Export Selected Frames...", [this]() { GetEditWidget()->ExportSelectedFrames(); });
	menu->addAction("Export All Frames...", [this]() { GetEditWidget()->ExportAllFrames(); });
	menu->addSeparator();
	menu->addAction("New Sprite from Images...", this, &SpriteAssetProvider::OnNewSpriteFromImages);
	menu->addAction("New Sprite from Folder...", this, &SpriteAssetProvider::OnNewSpriteFromFolder);
}

bool SpriteAssetProvider::CanLoad(const QString& fileName, FILE* file) const
{
	return IsSpriteFile(file);
}

AssetLoadData SpriteAssetProvider::Load(const QString& fileName, FILE* file)
{
	const auto filePath = std::filesystem::u8path(fileName.toStdString());
	auto document = LoadSpriteDocument(filePath, file);
	auto asset = std::make_unique<SpriteAsset>(QString{fileName}, _application, this, std::move(document));
	return asset;
}

bool SpriteAssetProvider::IsCandidateForLoading(const QString& fileName, FILE* file) const
{
	return IsSpriteFile(file);
}

SpriteEditWidget* SpriteAssetProvider::GetEditWidget()
{
	if (!_editWidget)
	{
		_editWidget = new SpriteEditWidget(_application, this);
		_editWidget->SetAsset(GetCurrentAsset());
	}

	return _editWidget;
}

void SpriteAssetProvider::OnActiveAssetChanged(Asset* asset)
{
	_currentAsset = asset && asset->GetProvider() == this ? static_cast<SpriteAsset*>(asset) : GetDummyAsset();

	if (_editWidget)
	{
		_editWidget->SetAsset(_currentAsset);
	}
}

void SpriteAssetProvider::OnNewSpriteFromImages()
{
	QStringList files = QFileDialog::getOpenFileNames(
		_application->GetMainWindow(), "New Sprite from Images", {},
		"Images (*.png *.bmp *.tga *.jpg *.jpeg);;All Files (*.*)");

	if (files.isEmpty())
	{
		return;
	}

	CreateNewSpriteFromFiles(files);
}

void SpriteAssetProvider::OnNewSpriteFromFolder()
{
	const QString folder = QFileDialog::getExistingDirectory(
		_application->GetMainWindow(), "New Sprite from Folder");

	if (folder.isEmpty())
	{
		return;
	}

	const auto metadata = LoadSpriteExportMetadata(std::filesystem::u8path(folder.toStdString()));
	QStringList files;

	if (metadata.Present)
	{
		for (const auto& entry : metadata.Entries)
		{
			for (const auto& frame : entry.Frames)
			{
				files.append(QDir{folder}.filePath(QString::fromStdString(frame.FileName)));
			}
		}
	}
	else
	{
		const QDir dir{folder};
		for (const auto& entry : dir.entryInfoList({"*.png", "*.bmp", "*.tga", "*.jpg", "*.jpeg"}, QDir::Files, QDir::Name))
		{
			files.append(entry.absoluteFilePath());
		}
	}

	if (files.isEmpty())
	{
		QMessageBox::information(_application->GetMainWindow(), "New Sprite", "No supported images were found in the selected folder.");
		return;
	}

	if (!metadata.Present)
	{
		QCollator collator;
		collator.setNumericMode(true);
		collator.setCaseSensitivity(Qt::CaseInsensitive);
		std::sort(files.begin(), files.end(), [&](const QString& lhs, const QString& rhs)
		{
			return collator.compare(QFileInfo{lhs}.fileName(), QFileInfo{rhs}.fileName()) < 0;
		});
	}

	CreateNewSpriteFromFiles(files);
}

void SpriteAssetProvider::CreateNewSpriteFromFiles(const QStringList& files)
{
	SpriteEditWidget* widget = GetEditWidget();

	std::vector<QImage> images;
	QStringList failed;
	images = LoadImages(files, &failed);

	if (images.empty())
	{
		QMessageBox::warning(_application->GetMainWindow(), "New Sprite", "None of the selected images could be loaded.");
		return;
	}

	if (!failed.isEmpty())
	{
		QMessageBox::warning(_application->GetMainWindow(), "New Sprite",
			QString{"The following images could not be loaded:\n%1"}.arg(failed.join('\n')));
	}

	SpriteImportMetadata metadata = LoadSpriteExportMetadata(std::filesystem::u8path(QFileInfo{files.first()}.absolutePath().toStdString()));
	if (metadata.Present)
	{
		// Only accept metadata if it describes exactly the selected files;
		// a stale sprite.meta in the same directory must not reorder or rename
		// an unrelated selection.
		QStringList metadataNames;
		for (const auto& entry : metadata.Entries)
		{
			for (const auto& frame : entry.Frames)
			{
				metadataNames.append(QString::fromStdString(frame.FileName));
			}
		}
		QStringList selectedNames;
		for (const auto& file : files)
		{
			selectedNames.append(QFileInfo{file}.fileName());
		}
		metadataNames.sort(Qt::CaseInsensitive);
		selectedNames.sort(Qt::CaseInsensitive);
		if (metadataNames != selectedNames)
		{
			metadata = {};
		}
	}
	auto result = widget->CreateSpriteFromImages(images, metadata.Present ? &metadata : nullptr, files);

	if (!result.Document.HasFrames())
	{
		if (!result.Error.empty())
		{
			QMessageBox::critical(_application->GetMainWindow(), "New Sprite", QString::fromStdString(result.Error));
		}
		return;
	}

	QString fileName = QFileDialog::getSaveFileName(
		_application->GetMainWindow(), "Save New Sprite", {},
		"Sprite Files (*.spr);;All Files (*.*)");

	if (fileName.isEmpty())
	{
		return;
	}

	if (QFileInfo{fileName}.suffix().isEmpty())
	{
		fileName += ".spr";
	}

	try
	{
		SaveSpriteDocument(std::filesystem::u8path(fileName.toStdString()), result.Document);
	}
	catch (const AssetException& e)
	{
		QMessageBox::critical(_application->GetMainWindow(), "Error", e.what());
		return;
	}

	_application->LoadFile(fileName);
}
}
