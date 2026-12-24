#include <QSettings>

#include "plugins/halflife/studiomodel/ModelToolSettings.hpp"

void ModelToolSettings::LoadSettings()
{
	_settings->beginGroup(SettingsGroup);

	_decompilerPath = _settings->value(QStringLiteral("DecompilerPath")).toString();
	_compilerPath = _settings->value(QStringLiteral("CompilerPath")).toString();
	_outputDirectory = _settings->value(QStringLiteral("OutputDirectory")).toString();

	_settings->endGroup();
}

void ModelToolSettings::SaveSettings()
{
	_settings->beginGroup(SettingsGroup);

	_settings->setValue(QStringLiteral("DecompilerPath"), _decompilerPath);
	_settings->setValue(QStringLiteral("CompilerPath"), _compilerPath);
	_settings->setValue(QStringLiteral("OutputDirectory"), _outputDirectory);

	_settings->endGroup();
}
