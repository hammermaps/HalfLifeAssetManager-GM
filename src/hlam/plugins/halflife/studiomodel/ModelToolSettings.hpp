#pragma once

#include <QString>

#include "settings/BaseSettings.hpp"

/**
*\t@brief Persistent program paths and defaults for the model tools.
*/
class ModelToolSettings final : public BaseSettings
{
public:
	static constexpr auto SettingsGroup{"Tools/ModelTools"};

	using BaseSettings::BaseSettings;

	void LoadSettings() override;
	void SaveSettings() override;

	/**
	*\t@brief Explicit path to the decompiler. Empty means "search next to HLAM".
	*/
	const QString& GetDecompilerPath() const { return _decompilerPath; }

	void SetDecompilerPath(const QString& path) { _decompilerPath = path; }

	/**
	*\t@brief Explicit path to studiomdl. Empty means "search next to HLAM".
	*/
	const QString& GetCompilerPath() const { return _compilerPath; }

	void SetCompilerPath(const QString& path) { _compilerPath = path; }

	/**
	*\t@brief Last output directory used for decompiling.
	*/
	const QString& GetOutputDirectory() const { return _outputDirectory; }

	void SetOutputDirectory(const QString& directory) { _outputDirectory = directory; }

private:
	QString _decompilerPath;

	QString _compilerPath;

	QString _outputDirectory;
};
