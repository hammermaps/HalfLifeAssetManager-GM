#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>

#include "application/AssetManager.hpp"
#include "application/AssetList.hpp"
#include "filesystem/FileSystem.hpp"
#include "qt/QtLogging.hpp"
#include "ui/MainWindow.hpp"

#include "plugins/halflife/bsp/BspAsset.hpp"
#include "plugins/halflife/bsp/BspAssetProvider.hpp"
#include "plugins/halflife/bsp/MapDecompilerDialog.hpp"
#include "plugins/halflife/bsp/MapDecompilerJob.hpp"
#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"
#include "plugins/halflife/bsp/MapDecompilerSettings.hpp"

namespace bsp
{
BspAssetProvider::BspAssetProvider(AssetManager* application,
	const std::shared_ptr<MapDecompilerSettings>& settings,
	studiomdl::StudioModelRenderer* studioModelRenderer,
	StudioModelSettings* studioModelSettings)
	: AssetProvider{application}
	, _application{application}
	, _settings{settings}
	, _studioModelRenderer{studioModelRenderer}
	, _studioModelSettings{studioModelSettings}
	, _batchJob{new MapDecompilerJob{application, this}}
{
	connect(_application->GetAssets(), &AssetList::ActiveAssetChanged,
		this, &BspAssetProvider::OnActiveAssetChanged);

	connect(_batchJob, &MapDecompilerJob::Finished, this, &BspAssetProvider::OnBatchJobFinished);
}

BspAssetProvider::~BspAssetProvider() = default;

QMenu* BspAssetProvider::CreateToolMenu()
{
	if (!_toolMenu)
	{
		_toolMenu = new QMenu{QStringLiteral("Half-Life Map")};

		_decompileMapAction = _toolMenu->addAction(QStringLiteral("Decompile Map..."),
			this, &BspAssetProvider::OnDecompileMap);

		_toolMenu->addAction(QStringLiteral("Decompile Maps in Folder..."),
			this, &BspAssetProvider::OnDecompileMapsInFolder);

		_toolMenu->addSeparator();

		_cancelAction = _toolMenu->addAction(QStringLiteral("Cancel Decompilation"),
			this, &BspAssetProvider::OnCancelDecompilation);

		_cancelAction->setEnabled(false);
	}

	return _toolMenu;
}

void BspAssetProvider::PopulateAssetMenu(QMenu* menu)
{
	// Shortcut for the map that is currently open; the tool menu above covers any file
	// and whole folders.
	menu->addAction(QStringLiteral("Decompile Map..."), this, &BspAssetProvider::OnDecompileMap);
}

bool BspAssetProvider::CanLoad(const QString& fileName, FILE* file) const
{
	return IsBspFile(file);
}

bool BspAssetProvider::IsCandidateForLoading(const QString& fileName, FILE* file) const
{
	return CanLoad(fileName, file);
}

AssetLoadData BspAssetProvider::Load(const QString& fileName, FILE* file)
{
	// Geometry is needed for the 3D view, so load it up front; the overview uses the same data.
	auto data = LoadBspFileWithGeometry(fileName.toStdString(), file);

	auto fileSystem = std::make_unique<FileSystem>();

	_application->InitializeFileSystem(*fileSystem, fileName);

	return std::make_unique<BspAsset>(QString{fileName}, _application, this, std::move(data),
		std::move(fileSystem), _studioModelRenderer, _studioModelSettings);
}

BspAsset* BspAssetProvider::GetCurrentAsset() const
{
	return _currentAsset;
}

void BspAssetProvider::OnActiveAssetChanged(Asset* asset)
{
	auto* bspAsset = qobject_cast<BspAsset*>(asset);

	if (!_currentAsset.isNull() && _currentAsset != bspAsset)
	{
		_currentAsset->Deactivate();
	}

	_currentAsset = bspAsset;

	if (bspAsset)
	{
		bspAsset->Activate();
	}
}

void BspAssetProvider::OnDecompileMap()
{
	MapDecompilerDialog dialog{_application, _settings.get(), _application->GetMainWindow()};

	if (!_currentAsset.isNull())
	{
		dialog.SetMapFile(_currentAsset->GetFileName());
	}
	else
	{
		const auto mapFile = QFileDialog::getOpenFileName(_application->GetMainWindow(),
			QStringLiteral("Select Map File"), QString{}, QStringLiteral("Half-Life maps (*.bsp);;All Files (*.*)"));

		if (mapFile.isEmpty())
		{
			return;
		}

		dialog.SetMapFile(mapFile);
	}

	dialog.exec();
}

void BspAssetProvider::OnDecompileMapsInFolder()
{
	if (_batchJob->IsRunning())
	{
		return;
	}

	const auto directory = QFileDialog::getExistingDirectory(_application->GetMainWindow(),
		QStringLiteral("Select Folder Containing Maps"),
		_settings->GetOptions().DestinationDirectory);

	if (directory.isEmpty())
	{
		return;
	}

	const auto entries = QDir{directory}.entryList({QStringLiteral("*.bsp"), QStringLiteral("*.BSP")},
		QDir::Filter::Files, QDir::SortFlag::Name);

	if (entries.isEmpty())
	{
		QMessageBox::information(_application->GetMainWindow(), QStringLiteral("Decompile Maps"),
			QStringLiteral("No .bsp files found in the selected folder."));
		return;
	}

	_batchFiles.clear();

	for (const auto& entry : entries)
	{
		_batchFiles.append(QDir{directory}.absoluteFilePath(entry));
	}

	_batchIndex = 0;
	_batchSucceeded = 0;
	_batchFailed = 0;

	_application->GetLogger()->info("Decompiling {} map(s) from \"{}\"", _batchFiles.size(),
		QDir::toNativeSeparators(directory));

	if (_cancelAction)
	{
		_cancelAction->setEnabled(true);
	}

	StartNextBatchFile();
}

void BspAssetProvider::OnCancelDecompilation()
{
	if (_batchJob->IsRunning())
	{
		// Cancelling clears the queue: the user asked to stop, not to skip one file.
		_batchFiles.clear();
		_batchJob->Cancel();
	}
}

void BspAssetProvider::StartNextBatchFile()
{
	if (_batchIndex >= _batchFiles.size())
	{
		if (_cancelAction)
		{
			_cancelAction->setEnabled(false);
		}

		_application->GetLogger()->info("Map decompilation finished: {} succeeded, {} failed",
			_batchSucceeded, _batchFailed);

		return;
	}

	const auto fileName = _batchFiles[_batchIndex];

	const auto program = FindMapDecompilerProgram(_settings->GetProgramPath());

	if (!program.IsValid())
	{
		if (_cancelAction)
		{
			_cancelAction->setEnabled(false);
		}

		QMessageBox::warning(_application->GetMainWindow(), QStringLiteral("Decompile Maps"),
			QStringLiteral("The map decompiler program could not be found. "
				"Set its path in Tools > Options > Map Decompiler."));

		return;
	}

	// Per-file destination: an explicit setting wins, otherwise each map goes next to itself.
	MapDecompilerOptions options = _settings->GetOptions();

	if (options.DestinationDirectory.isEmpty())
	{
		options.DestinationDirectory = QFileInfo{fileName}.absolutePath();
	}

	if (!_batchJob->Start(program, options, fileName))
	{
		_application->GetLogger()->error("Could not start decompiling \"{}\": {}",
			QDir::toNativeSeparators(fileName), _batchJob->GetLastError());

		++_batchFailed;
		++_batchIndex;

		StartNextBatchFile();
	}
}

void BspAssetProvider::OnBatchJobFinished(bool success, const QString& mapFileName,
	const QString& wadFileName, const QString& errorMessage)
{
	if (success)
	{
		++_batchSucceeded;
	}
	else
	{
		++_batchFailed;

		if (!errorMessage.isEmpty())
		{
			_application->GetLogger()->error("{}", errorMessage);
		}
	}

	++_batchIndex;

	StartNextBatchFile();
}
}
