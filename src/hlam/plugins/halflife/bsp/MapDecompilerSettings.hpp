#pragma once

#include <QString>

#include "plugins/halflife/bsp/MapDecompilerOptions.hpp"

#include "settings/BaseSettings.hpp"

/**
*\t@brief Persistent defaults for the map decompiler and the optional program path override.
*/
class MapDecompilerSettings final : public BaseSettings
{
public:
	static constexpr auto SettingsGroup{"Tools/MapDecompiler"};

	using BaseSettings::BaseSettings;

	void LoadSettings() override;
	void SaveSettings() override;

	const MapDecompilerOptions& GetOptions() const { return _options; }

	void SetOptions(const MapDecompilerOptions& options) { _options = options; }

	/**
	*\t@brief Explicit path to MapDecompilerCmdLine.dll/.exe. Empty means "search next to HLAM".
	*/
	const QString& GetProgramPath() const { return _programPath; }

	void SetProgramPath(const QString& path) { _programPath = path; }

private:
	MapDecompilerOptions _options;

	QString _programPath;
};
