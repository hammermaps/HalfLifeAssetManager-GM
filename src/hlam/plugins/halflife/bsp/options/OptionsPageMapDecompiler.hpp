#pragma once

#include <memory>

#include <QString>
#include <QWidget>

#include "ui/options/OptionsPage.hpp"

class AssetManager;
class MapDecompilerSettings;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;

extern const QString OptionsPageMapDecompilerCategory;
extern const QString OptionsPageMapDecompilerId;

/**
*\t@brief Options page for the map decompiler: program path and default options.
*/
class OptionsPageMapDecompiler final : public OptionsPage
{
public:
	explicit OptionsPageMapDecompiler(const std::shared_ptr<MapDecompilerSettings>& mapDecompilerSettings);
	~OptionsPageMapDecompiler();

private:
	const std::shared_ptr<MapDecompilerSettings> _mapDecompilerSettings;
};

class OptionsPageMapDecompilerWidget final : public OptionsWidget
{
	Q_OBJECT

public:
	OptionsPageMapDecompilerWidget(AssetManager* application, MapDecompilerSettings* mapDecompilerSettings);
	~OptionsPageMapDecompilerWidget();

	void ApplyChanges() override;

private slots:
	void OnBrowseProgram();

	void OnClearProgram();

	void OnStrategyChanged();

private:
	void UpdateProgramLabel();

	void UpdateTreeOnlyOptionsEnabled();

	AssetManager* const _application;

	MapDecompilerSettings* const _mapDecompilerSettings;

	QLineEdit* _programEdit{};

	QLabel* _detectedLabel{};

	QComboBox* _strategyCombo{};

	QComboBox* _brushOptimizationCombo{};

	QCheckBox* _applyNullCheck{};

	QCheckBox* _originBrushesCheck{};

	QCheckBox* _mergeBrushesCheck{};

	QCheckBox* _includeLiquidsCheck{};

	QCheckBox* _generateWadCheck{};
};
