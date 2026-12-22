#include <algorithm>
#include <filesystem>

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStringList>

#include "application/AssetIO.hpp"
#include "filesystem/FileSystem.hpp"
#include "filesystem/FileSystemConstants.hpp"

#include "formats/liblist/LiblistReader.hpp"
#include "formats/pak/PakMount.hpp"

#include "qt/QtLogging.hpp"

#include "settings/GameConfigurationsSettings.hpp"

namespace
{
QString NormalizeMountedArchivePath(const QString& path)
{
	const QFileInfo info{path};
	const QString canonical = info.canonicalFilePath();
	if (!canonical.isEmpty())
	{
		return canonical;
	}

	return info.absoluteFilePath();
}

bool MountedPathEquals(const QString& lhs, const QString& rhs)
{
#if defined(Q_OS_WIN)
	return lhs.compare(rhs, Qt::CaseInsensitive) == 0;
#else
	return lhs == rhs;
#endif
}

bool HasPackageExtension(const QString& path)
{
	return path.endsWith(".pak", Qt::CaseInsensitive) || path.endsWith(".pxpak", Qt::CaseInsensitive);
}
}

GameConfigurationsSettings::GameConfigurationsSettings(QSettings* settings, std::shared_ptr<spdlog::logger> logger)
	: BaseSettings(settings)
	, _logger(logger)
{
	_steamLanguage = QString::fromStdString(std::string{DefaultSteamLanguage});
}

void GameConfigurationsSettings::LoadSettings()
{
	RemoveAll();

	_mountedArchives.clear();

	_settings->beginGroup("GameConfigurations");

	_checkHDDirectories = _settings->value("CheckHDDirectories", _checkHDDirectories).toBool();
	_checkAddonDirectories = _settings->value("CheckAddonDirectories", _checkAddonDirectories).toBool();
	_checkDownloadsDirectories = _settings->value("CheckDownloadsDirectories", _checkDownloadsDirectories).toBool();

	_steamLanguage = _settings->value("SteamLanguage", QString::fromStdString(std::string{DefaultSteamLanguage}))
		.toString();

	if (std::find(SteamLanguages.begin(), SteamLanguages.end(), _steamLanguage.toStdString()) == SteamLanguages.end())
	{
		_steamLanguage = QString::fromStdString(std::string{DefaultSteamLanguage});
	}

	const int configurationCount = _settings->beginReadArray("List");

	for (int i = 0; i < configurationCount; ++i)
	{
		_settings->setArrayIndex(i);

		const auto configurationId{_settings->value("Id").toUuid()};

		if (!configurationId.isNull())
		{
			GameConfiguration configuration
			{
				.Id = configurationId,
				.Name = _settings->value("Name").toString(),
				.GameExecutable = _settings->value("GameExecutable").toString(),
				.BaseGameDirectory = _settings->value("BaseGameDirectory").toString(),
				.ModDirectory = _settings->value("ModDirectory").toString()
			};

			AddConfiguration(std::make_unique<GameConfiguration>(std::move(configuration)));
		}
		else
		{
			_logger->error("Game configuration \"{}\" has invalid settings data", i);
		}
	}

	_settings->endArray();

	SetDefaultConfiguration(_settings->value("DefaultConfigurationId").toUuid());

	const QStringList mountedArchives = _settings->value("MountedArchives").toStringList();
	for (const QString& path : mountedArchives)
	{
		const QFileInfo info{path};
		if (!info.exists() || !info.isFile() || !HasPackageExtension(path))
		{
			continue;
		}

		const QString normalized = NormalizeMountedArchivePath(path);
		const std::string storedPath = normalized.toStdString();
		const bool duplicate = std::any_of(_mountedArchives.begin(), _mountedArchives.end(),
			[&](const std::string& existing)
			{
				return MountedPathEquals(QString::fromStdString(existing), normalized);
			});

		if (!duplicate && !storedPath.empty())
		{
			_mountedArchives.push_back(storedPath);
		}
	}

	_settings->endGroup();
}

void GameConfigurationsSettings::SaveSettings()
{
	_settings->beginGroup("GameConfigurations");

	_settings->setValue("CheckHDDirectories", _checkHDDirectories);
	_settings->setValue("CheckAddonDirectories", _checkAddonDirectories);
	_settings->setValue("CheckDownloadsDirectories", _checkDownloadsDirectories);
	_settings->setValue("SteamLanguage", _steamLanguage);

	_settings->remove("List");

	_settings->beginWriteArray("List", _gameConfigurations.size());

	for (int i = 0; i < _gameConfigurations.size(); ++i)
	{
		const auto configuration = _gameConfigurations[i].get();

		_settings->setArrayIndex(i);

		_settings->setValue("Id", configuration->Id);
		_settings->setValue("Name", configuration->Name);
		_settings->setValue("GameExecutable", configuration->GameExecutable);
		_settings->setValue("BaseGameDirectory", configuration->BaseGameDirectory);
		_settings->setValue("ModDirectory", configuration->ModDirectory);
	}

	_settings->endArray();

	_settings->setValue("DefaultConfigurationId", _defaultConfiguration);

	QStringList mountedArchives;
	for (const auto& archivePath : _mountedArchives)
	{
		mountedArchives.push_back(QString::fromStdString(archivePath));
	}
	_settings->setValue("MountedArchives", mountedArchives);

	_settings->endGroup();
}

bool GameConfigurationsSettings::ShouldCheckHDDirectories() const
{
	return _checkHDDirectories;
}

void GameConfigurationsSettings::SetCheckHDDirectories(bool value)
{
	_checkHDDirectories = value;
}

bool GameConfigurationsSettings::ShouldCheckAddonDirectories() const
{
	return _checkAddonDirectories;
}

void GameConfigurationsSettings::SetCheckAddonDirectories(bool value)
{
	_checkAddonDirectories = value;
}

bool GameConfigurationsSettings::ShouldCheckDownloadsDirectories() const
{
	return _checkDownloadsDirectories;
}

void GameConfigurationsSettings::SetCheckDownloadsDirectories(bool value)
{
	_checkDownloadsDirectories = value;
}

QString GameConfigurationsSettings::GetSteamLanguage() const
{
	return _steamLanguage;
}

void GameConfigurationsSettings::SetSteamLanguage(const QString& value)
{
	_steamLanguage = value;
}

std::vector<const GameConfiguration*> GameConfigurationsSettings::GetConfigurations() const
{
	std::vector<const GameConfiguration*> configurations;

	configurations.reserve(_gameConfigurations.size());

	std::transform(_gameConfigurations.begin(), _gameConfigurations.end(), std::back_inserter(configurations),
		[](const auto& configuration)
		{
			return configuration.get();
		});

	return configurations;
}

const GameConfiguration* GameConfigurationsSettings::GetConfigurationById(const QUuid& id) const
{
	if (auto it = std::find_if(_gameConfigurations.begin(), _gameConfigurations.end(),
		[&](const auto& configuration)
		{
			return configuration->Id == id;
		}
	); it != _gameConfigurations.end())
	{
		return it->get();
	}

	return nullptr;
}

const GameConfiguration* GameConfigurationsSettings::FindConfigurationByModDirectory(const QString& modDirectory) const
{
	if (auto it = std::find_if(_gameConfigurations.begin(), _gameConfigurations.end(),
		[&](const auto& configuration)
		{
			return configuration->ModDirectory == modDirectory;
		}
	); it != _gameConfigurations.end())
	{
		return it->get();
	}

	return nullptr;
}

void GameConfigurationsSettings::AddConfiguration(std::unique_ptr<GameConfiguration>&& configuration)
{
	auto& ref = _gameConfigurations.emplace_back(std::move(configuration));

	SanitizeConfiguration(*ref);

	emit ConfigurationAdded(ref.get());
}

void GameConfigurationsSettings::RemoveConfiguration(const QUuid& id)
{
	if (auto it = std::find_if(_gameConfigurations.begin(), _gameConfigurations.end(),
		[&](const auto& configuration)
		{
			return configuration->Id == id;
		}
	); it != _gameConfigurations.end())
	{
		if (_defaultConfiguration == id)
		{
			SetDefaultConfiguration({});
		}

		const std::unique_ptr<GameConfiguration> gameConfiguration{std::move(*it)};

		_gameConfigurations.erase(it);

		emit ConfigurationRemoved(gameConfiguration.get());
	}
}

void GameConfigurationsSettings::UpdateConfiguration(const GameConfiguration& configuration)
{
	auto target = const_cast<GameConfiguration*>(GetConfigurationById(configuration.Id));

	if (!target)
	{
		_logger->error("Invalid configuration id passed to UpdateConfiguration");
		return;
	}

	*target = configuration;

	SanitizeConfiguration(*target);

	emit ConfigurationUpdated(target);
}

void GameConfigurationsSettings::RemoveAll()
{
	SetDefaultConfiguration(QUuid{});

	for (auto it = _gameConfigurations.begin(); it != _gameConfigurations.end();)
	{
		const std::unique_ptr<GameConfiguration> gameConfiguration{std::move(*it)};
		it = _gameConfigurations.erase(it);
		emit ConfigurationRemoved(gameConfiguration.get());
	}
}

void GameConfigurationsSettings::SetDefaultConfiguration(const QUuid& id)
{
	if (_defaultConfiguration != id)
	{
		const auto current = GetConfigurationById(id);

		if (!id.isNull() && !current)
		{
			_logger->error("Invalid configuration id passed to SetDefaultConfiguration");
			return;
		}

		const auto previous = GetConfigurationById(_defaultConfiguration);

		_defaultConfiguration = id;

		emit DefaultConfigurationChanged(current, previous);
	}
}

bool GameConfigurationsSettings::MountArchive(std::string archivePath)
{
	const QString path = NormalizeMountedArchivePath(QString::fromStdString(archivePath));
	if (path.isEmpty() || !HasPackageExtension(path))
	{
		return false;
	}

	const QFileInfo info{path};
	if (!info.exists() || !info.isFile())
	{
		return false;
	}

	const bool alreadyMounted = std::any_of(_mountedArchives.begin(), _mountedArchives.end(),
		[&](const std::string& existing)
		{
			return MountedPathEquals(QString::fromStdString(existing), path);
		});
	if (alreadyMounted)
	{
		return true;
	}

	try
	{
		// Validate readability without loading the directory entries' payloads.
		pak::MountedArchive::Open(std::filesystem::u8path(path.toStdString()));
	}
	catch (const AssetException& e)
	{
		_logger->error("Unable to mount package \"{}\": {}", path.toStdString(), e.what());
		return false;
	}

	_mountedArchives.push_back(path.toStdString());
	emit MountedArchivesChanged();
	return true;
}

bool GameConfigurationsSettings::IsArchiveMounted(std::string_view archivePath) const
{
	const QString path = NormalizeMountedArchivePath(QString::fromStdString(std::string{archivePath}));
	return std::any_of(_mountedArchives.begin(), _mountedArchives.end(),
		[&](const std::string& existing)
		{
			return MountedPathEquals(QString::fromStdString(existing), path);
		});
}

void GameConfigurationsSettings::UnmountArchive(std::string_view archivePath)
{
	const QString path = NormalizeMountedArchivePath(QString::fromStdString(std::string{archivePath}));

	const auto newEnd = std::remove_if(_mountedArchives.begin(), _mountedArchives.end(),
		[&](const std::string& existing)
		{
			return MountedPathEquals(QString::fromStdString(existing), path);
		});

	if (newEnd == _mountedArchives.end())
	{
		return;
	}

	_mountedArchives.erase(newEnd, _mountedArchives.end());
	emit MountedArchivesChanged();
}

void GameConfigurationsSettings::MoveMountedArchive(std::string_view archivePath, int delta)
{
	if (delta == 0 || _mountedArchives.size() < 2)
	{
		return;
	}

	const QString path = NormalizeMountedArchivePath(QString::fromStdString(std::string{archivePath}));
	const auto it = std::find_if(_mountedArchives.begin(), _mountedArchives.end(),
		[&](const std::string& existing)
		{
			return MountedPathEquals(QString::fromStdString(existing), path);
		});
	if (it == _mountedArchives.end())
	{
		return;
	}

	const int oldIndex = static_cast<int>(std::distance(_mountedArchives.begin(), it));
	const int newIndex = std::clamp(oldIndex + delta, 0, static_cast<int>(_mountedArchives.size()) - 1);
	if (newIndex == oldIndex)
	{
		return;
	}

	std::string value = std::move(*it);
	_mountedArchives.erase(_mountedArchives.begin() + oldIndex);
	_mountedArchives.insert(_mountedArchives.begin() + newIndex, std::move(value));
	emit MountedArchivesChanged();
}

void GameConfigurationsSettings::NotifyFileSystemsChanged()
{
	emit MountedArchivesChanged();
}

void GameConfigurationsSettings::InitializeFileSystem(IFileSystem& fileSystem, const QString& assetFileName) const
{
	fileSystem.RemoveAllSearchPaths();

	const auto [configuration, isDefault] = DetectGameConfiguration(assetFileName);

	if (isDefault)
	{
		const std::filesystem::path assetPath{assetFileName.toStdString()};
		const auto baseGameDirectoryPath = IsFileInGameAssetsDirectory(assetPath);

		if (baseGameDirectoryPath)
		{
			const auto baseGameDirectory = QString::fromStdString(baseGameDirectoryPath->string());

			AddConfigurationToFileSystem(fileSystem, GameConfiguration{.BaseGameDirectory = baseGameDirectory});

			_logger->trace(
				"Using auto-detected game configuration for asset \"{}\" based on base game directory \"{}\"",
				assetFileName, baseGameDirectory);
		}
	}

	if (configuration)
	{
		AddConfigurationToFileSystem(fileSystem, *configuration);

		// See if it's a mod with a fallback_dir.
		if (!configuration->ModDirectory.isEmpty())
		{
			const auto liblistFileName = QDir::toNativeSeparators(configuration->ModDirectory + "/liblist.gam");

			if (auto liblist = LiblistReader::Read(liblistFileName.toStdString()); liblist)
			{
				const QString fallbackDirectory = QString::fromStdString((*liblist)["fallback_dir"]);

				if (!fallbackDirectory.isEmpty())
				{
					const QString path = QFileInfo{configuration->ModDirectory}.absolutePath();
					const QString modDirectory = path + '/' + fallbackDirectory;

					const auto fallbackConfiguration = FindConfigurationByModDirectory(modDirectory);

					if (fallbackConfiguration)
					{
						AddConfigurationToFileSystem(fileSystem, *fallbackConfiguration);
					}
				}
			}
		}
	}

	// Explicitly mounted packages follow configured game directories (packages
	// auto-mounted there keep engine loose/archive priority), in user order.
	for (const auto& archivePath : _mountedArchives)
	{
		std::string path = archivePath;
		if (!fileSystem.AddArchiveSearchPath(std::move(path)))
		{
			_logger->warn("Mounted package \"{}\" could not be opened", archivePath);
		}
	}
}

void GameConfigurationsSettings::SanitizeConfiguration(GameConfiguration& configuration)
{
	configuration.GameExecutable = QFileInfo{configuration.GameExecutable}.absoluteFilePath();
	configuration.BaseGameDirectory = QFileInfo{configuration.BaseGameDirectory}.absoluteFilePath();
	configuration.ModDirectory = QFileInfo{configuration.ModDirectory}.absoluteFilePath();
}

void GameConfigurationsSettings::AddConfigurationToFileSystem(
	IFileSystem& fileSystem, const GameConfiguration& configuration) const
{
	const auto language = GetSteamLanguage().toStdString();
	const bool hasLanguage = language != DefaultSteamLanguage;

	const auto addGameDirectory = [&](const std::string& directory)
	{
		if (ShouldCheckAddonDirectories())
		{
			fileSystem.AddSearchPath(directory + "_addon");
		}

		if (hasLanguage)
		{
			fileSystem.AddSearchPath(directory + "_" + language);
		}

		if (ShouldCheckHDDirectories())
		{
			fileSystem.AddSearchPath(directory + "_hd");
		}

		fileSystem.AddSearchPath(std::string{directory});

		if (ShouldCheckDownloadsDirectories())
		{
			fileSystem.AddSearchPath(directory + "_downloads");
		}
	};

	const auto gameDir{configuration.BaseGameDirectory.toStdString()};
	const auto modDir{configuration.ModDirectory.toStdString()};

	//Add mod dirs first since they override game dirs
	if (!modDir.empty() && gameDir != modDir)
	{
		addGameDirectory(modDir);
	}

	if (!gameDir.empty())
	{
		addGameDirectory(gameDir);
	}
}

std::pair<const GameConfiguration*, bool> GameConfigurationsSettings::DetectGameConfiguration(
	const QString& assetFileName) const
{
	const QFileInfo file{assetFileName};

	const auto directory = file.absolutePath();

	// Search mod directories first in case a mod was added as both a mod and base game.
	// Mods fall back on the base game for assets so configurations with that setup will work better.
	for (const auto& configuration : _gameConfigurations)
	{
		if (!configuration->ModDirectory.isEmpty()
			&& directory.startsWith(configuration->ModDirectory, Qt::CaseInsensitive))
		{
			_logger->trace("Using game configuration \"{}\" ({}) for asset \"{}\" based on mod directory \"{}\"",
				configuration->Name, configuration->Id,assetFileName, configuration->ModDirectory);
			return {configuration.get(), false};
		}
	}

	// Do 2 passes: first check for one with no mod directory, then one with.
	// This improves accuracy in edge cases where a mod overrides assets and the model is actually from the base game.
	for (int pass = 0; pass < 2; ++pass)
	{
		for (const auto& configuration : _gameConfigurations)
		{
			if (pass == 0 && !configuration->ModDirectory.isEmpty())
			{
				continue;
			}

			if (!configuration->BaseGameDirectory.isEmpty()
				&& directory.startsWith(configuration->BaseGameDirectory, Qt::CaseInsensitive))
			{
				_logger->trace(
					"Using game configuration \"{}\" ({}) for asset \"{}\" based on base game directory \"{}\"",
					configuration->Name, configuration->Id, assetFileName, configuration->BaseGameDirectory);
				return {configuration.get(), false};
			}
		}
	}

	const auto configuration = GetDefaultConfiguration();

	if (configuration)
	{
		_logger->trace("Using default game configuration \"{}\" ({}) for asset \"{}\"",
			configuration->Name, configuration->Id, assetFileName);
	}
	else
	{
		_logger->trace("No game configuration for asset \"{}\"", assetFileName);
	}

	return {configuration, true};
}
