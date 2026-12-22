#include <QSettings>

#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"
#include "plugins/halflife/bsp/MapDecompilerSettings.hpp"

void MapDecompilerSettings::LoadSettings()
{
	_settings->beginGroup(SettingsGroup);

	_options.Strategy = MapDecompilerStrategyFromString(_settings->value("Strategy").toString());
	_options.ApplyNullToGeneratedFaces = _settings->value("ApplyNullToGeneratedFaces", false).toBool();
	_options.AlwaysGenerateOriginBrushes = _settings->value("GenerateOriginBrushes", false).toBool();
	_options.MergeBrushes = _settings->value("MergeBrushes", true).toBool();
	_options.IncludeLiquids = _settings->value("IncludeLiquids", true).toBool();
	_options.BrushOptimization = MapDecompilerBrushOptimizationFromString(
		_settings->value("BrushOptimization").toString());
	_options.GenerateWadFile = _settings->value("GenerateWadFile", true).toBool();
	_options.DestinationDirectory = _settings->value("DestinationDirectory").toString();

	_options.TriggerEntityWildcards.clear();
	const int wildcardCount = _settings->beginReadArray("TriggerWildcards");
	for (int i = 0; i < wildcardCount; ++i)
	{
		_settings->setArrayIndex(i);

		const auto wildcard = _settings->value("Wildcard").toString().trimmed();

		if (!wildcard.isEmpty())
		{
			_options.TriggerEntityWildcards.append(wildcard);
		}
	}
	_settings->endArray();

	_programPath = _settings->value("ProgramPath").toString();

	_settings->endGroup();
}

void MapDecompilerSettings::SaveSettings()
{
	_settings->beginGroup(SettingsGroup);

	_settings->setValue("Strategy", MapDecompilerStrategyToString(_options.Strategy));
	_settings->setValue("ApplyNullToGeneratedFaces", _options.ApplyNullToGeneratedFaces);
	_settings->setValue("GenerateOriginBrushes", _options.AlwaysGenerateOriginBrushes);
	_settings->setValue("MergeBrushes", _options.MergeBrushes);
	_settings->setValue("IncludeLiquids", _options.IncludeLiquids);
	_settings->setValue("BrushOptimization", MapDecompilerBrushOptimizationToString(_options.BrushOptimization));
	_settings->setValue("GenerateWadFile", _options.GenerateWadFile);
	_settings->setValue("DestinationDirectory", _options.DestinationDirectory);

	_settings->beginWriteArray("TriggerWildcards", _options.TriggerEntityWildcards.size());
	for (int i = 0; i < _options.TriggerEntityWildcards.size(); ++i)
	{
		_settings->setArrayIndex(i);
		_settings->setValue("Wildcard", _options.TriggerEntityWildcards[i]);
	}
	_settings->endArray();

	_settings->setValue("ProgramPath", _programPath);

	_settings->endGroup();
}
