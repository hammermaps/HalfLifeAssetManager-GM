#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QString>
#include <QUuid>

#include <spdlog/logger.h>

#include "settings/BaseSettings.hpp"

class IFileSystem;
class QSettings;

class GameConfiguration final
{
public:
	QUuid Id;
	QString Name;
	QString GameExecutable;
	QString BaseGameDirectory;
	QString ModDirectory;
};

class GameConfigurationsSettings final : public BaseSettings
{
	Q_OBJECT

public:
	explicit GameConfigurationsSettings(QSettings* settings, std::shared_ptr<spdlog::logger> logger);

	void LoadSettings() override;
	void SaveSettings() override;

	bool ShouldCheckHDDirectories() const;
	void SetCheckHDDirectories(bool value);

	bool ShouldCheckAddonDirectories() const;
	void SetCheckAddonDirectories(bool value);

	bool ShouldCheckDownloadsDirectories() const;
	void SetCheckDownloadsDirectories(bool value);

	QString GetSteamLanguage() const;
	void SetSteamLanguage(const QString& value);

	std::vector<const GameConfiguration*> GetConfigurations() const;

	const GameConfiguration* GetConfigurationById(const QUuid& id) const;

	const GameConfiguration* FindConfigurationByModDirectory(const QString& modDirectory) const;

	void AddConfiguration(std::unique_ptr<GameConfiguration>&& configuration);

	void RemoveConfiguration(const QUuid& id);

	void UpdateConfiguration(const GameConfiguration& configuration);

	void RemoveAll();

	const GameConfiguration* GetDefaultConfiguration() const { return GetConfigurationById(_defaultConfiguration); }

	void SetDefaultConfiguration(const QUuid& id);

	/**
	*	@brief Returns explicitly mounted PAK/PXPK archives in search priority order.
	*/
	std::vector<std::string> GetMountedArchives() const { return _mountedArchives; }

	/**
	*	@brief Explicitly mounts a package archive as a read-only game search path.
	*	The path is normalized to an absolute path. Returns false if the file cannot be mounted.
	*/
	bool MountArchive(std::string archivePath);

	bool IsArchiveMounted(std::string_view archivePath) const;

	/**
	*	@brief Unmounts an explicitly mounted package archive.
	*/
	void UnmountArchive(std::string_view archivePath);

	/**
	*	@brief Moves an explicitly mounted archive up or down in priority order.
	*	Earlier entries have higher priority.
	*/
	void MoveMountedArchive(std::string_view archivePath, int delta);

	/**
	*	@brief Emits MountedArchivesChanged so open assets recreate their filesystem view.
	*/
	void NotifyFileSystemsChanged();

	/**
	*	@brief Initializes a filesystem for an asset with the given filename.
	*	If the file is located in a game directory with a known configuration it will be used,
	*	otherwise the default configuration is used.
	*/
	void InitializeFileSystem(IFileSystem& fileSystem, const QString& assetFileName) const;

private:
	static void SanitizeConfiguration(GameConfiguration& configuration);

	void AddConfigurationToFileSystem(IFileSystem& fileSystem, const GameConfiguration& configuration) const;

	std::pair<const GameConfiguration*, bool> DetectGameConfiguration(const QString& assetFileName) const;

signals:
	void ConfigurationAdded(const GameConfiguration* configuration);
	void ConfigurationRemoved(const GameConfiguration* configuration);
	void ConfigurationUpdated(const GameConfiguration* configuration);

	void DefaultConfigurationChanged(const GameConfiguration* current, const GameConfiguration* previous);

	void MountedArchivesChanged();

private:
	const std::shared_ptr<spdlog::logger> _logger;

	bool _checkHDDirectories{false};
	bool _checkAddonDirectories{false};
	bool _checkDownloadsDirectories{false};

	QString _steamLanguage;

	std::vector<std::unique_ptr<GameConfiguration>> _gameConfigurations;

	QUuid _defaultConfiguration;

	std::vector<std::string> _mountedArchives;
};
