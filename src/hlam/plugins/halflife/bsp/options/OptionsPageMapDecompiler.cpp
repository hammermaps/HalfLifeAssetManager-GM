#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"
#include "ui/MainWindow.hpp"

#include "plugins/halflife/bsp/MapDecompilerOptions.hpp"
#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"
#include "plugins/halflife/bsp/MapDecompilerSettings.hpp"
#include "plugins/halflife/bsp/options/OptionsPageMapDecompiler.hpp"

const QString OptionsPageMapDecompilerCategory{QStringLiteral("Tools")};
const QString OptionsPageMapDecompilerId{QStringLiteral("MapDecompiler")};

OptionsPageMapDecompiler::OptionsPageMapDecompiler(
	const std::shared_ptr<MapDecompilerSettings>& mapDecompilerSettings)
	: _mapDecompilerSettings{mapDecompilerSettings}
{
	SetCategory(QString{OptionsPageMapDecompilerCategory});
	SetCategoryTitle(QStringLiteral("Tools"));
	SetId(QString{OptionsPageMapDecompilerId});
	SetPageTitle(QStringLiteral("Map Decompiler"));
	SetWidgetFactory([this](AssetManager* application)
		{
			return new OptionsPageMapDecompilerWidget{application, _mapDecompilerSettings.get()};
		});
}

OptionsPageMapDecompiler::~OptionsPageMapDecompiler() = default;

OptionsPageMapDecompilerWidget::OptionsPageMapDecompilerWidget(AssetManager* application,
	MapDecompilerSettings* mapDecompilerSettings)
	: _application{application}
	, _mapDecompilerSettings{mapDecompilerSettings}
{
	const auto& options = _mapDecompilerSettings->GetOptions();

	_programEdit = new QLineEdit{_mapDecompilerSettings->GetProgramPath(), this};
	_programEdit->setPlaceholderText(QStringLiteral("automatic (next to the HLAM executable)"));

	auto browseButton = new QPushButton{QStringLiteral("Browse..."), this};
	auto clearButton = new QPushButton{QStringLiteral("Automatic"), this};

	_detectedLabel = new QLabel{this};
	_detectedLabel->setWordWrap(true);

	auto programRow = new QHBoxLayout;
	programRow->addWidget(_programEdit, 1);
	programRow->addWidget(browseButton);
	programRow->addWidget(clearButton);

	_strategyCombo = new QComboBox{this};
	_strategyCombo->addItem(QStringLiteral("Tree"), static_cast<int>(MapDecompilerStrategy::Tree));
	_strategyCombo->addItem(QStringLiteral("Face to brush"), static_cast<int>(MapDecompilerStrategy::FaceToBrush));

	_applyNullCheck = new QCheckBox{QStringLiteral("Apply NULL to generated faces"), this};
	_originBrushesCheck = new QCheckBox{QStringLiteral("Always generate origin brushes"), this};
	_mergeBrushesCheck = new QCheckBox{QStringLiteral("Merge brushes"), this};
	_includeLiquidsCheck = new QCheckBox{QStringLiteral("Include liquids"), this};
	_generateWadCheck = new QCheckBox{QStringLiteral("Write _generated.wad for embedded textures"), this};

	_brushOptimizationCombo = new QComboBox{this};
	_brushOptimizationCombo->addItem(QStringLiteral("Best texture match"),
		static_cast<int>(MapDecompilerBrushOptimization::BestTextureMatch));
	_brushOptimizationCombo->addItem(QStringLiteral("Fewest brushes"),
		static_cast<int>(MapDecompilerBrushOptimization::FewestBrushes));

	int strategyIndex = _strategyCombo->findData(static_cast<int>(options.Strategy));
	_strategyCombo->setCurrentIndex(strategyIndex < 0 ? 0 : strategyIndex);

	int optimizationIndex = _brushOptimizationCombo->findData(static_cast<int>(options.BrushOptimization));
	_brushOptimizationCombo->setCurrentIndex(optimizationIndex < 0 ? 0 : optimizationIndex);

	_applyNullCheck->setChecked(options.ApplyNullToGeneratedFaces);
	_originBrushesCheck->setChecked(options.AlwaysGenerateOriginBrushes);
	_mergeBrushesCheck->setChecked(options.MergeBrushes);
	_includeLiquidsCheck->setChecked(options.IncludeLiquids);
	_generateWadCheck->setChecked(options.GenerateWadFile);

	auto form = new QFormLayout;

	form->addRow(QStringLiteral("Program"), programRow);
	form->addRow(QString{}, _detectedLabel);
	form->addRow(QStringLiteral("Default strategy"), _strategyCombo);
	form->addRow(QStringLiteral("Brush optimization"), _brushOptimizationCombo);
	form->addRow(QString{}, _applyNullCheck);
	form->addRow(QString{}, _originBrushesCheck);
	form->addRow(QString{}, _mergeBrushesCheck);
	form->addRow(QString{}, _includeLiquidsCheck);
	form->addRow(QString{}, _generateWadCheck);

	auto info = new QLabel{QStringLiteral(
		"The map decompiler is a separate program (GPL-2.0-only) that is bundled with "
		"Half-Life Asset Manager as MapDecompilerCmdLine. Only decompile maps you own or "
		"have permission to decompile."), this};
	info->setWordWrap(true);

	auto layout = new QVBoxLayout{this};
	layout->addLayout(form);
	layout->addWidget(info);
	layout->addStretch(1);

	connect(browseButton, &QPushButton::clicked, this, &OptionsPageMapDecompilerWidget::OnBrowseProgram);
	connect(clearButton, &QPushButton::clicked, this, &OptionsPageMapDecompilerWidget::OnClearProgram);
	connect(_strategyCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, &OptionsPageMapDecompilerWidget::OnStrategyChanged);

	UpdateProgramLabel();
	UpdateTreeOnlyOptionsEnabled();
}

OptionsPageMapDecompilerWidget::~OptionsPageMapDecompilerWidget() = default;

void OptionsPageMapDecompilerWidget::ApplyChanges()
{
	auto options = _mapDecompilerSettings->GetOptions();

	options.Strategy = static_cast<MapDecompilerStrategy>(_strategyCombo->currentData().toInt());
	options.BrushOptimization = static_cast<MapDecompilerBrushOptimization>(
		_brushOptimizationCombo->currentData().toInt());
	options.ApplyNullToGeneratedFaces = _applyNullCheck->isChecked();
	options.AlwaysGenerateOriginBrushes = _originBrushesCheck->isChecked();
	options.MergeBrushes = _mergeBrushesCheck->isChecked();
	options.IncludeLiquids = _includeLiquidsCheck->isChecked();
	options.GenerateWadFile = _generateWadCheck->isChecked();

	_mapDecompilerSettings->SetOptions(options);
	_mapDecompilerSettings->SetProgramPath(_programEdit->text().trimmed());
}

void OptionsPageMapDecompilerWidget::OnBrowseProgram()
{
	const auto fileName = QFileDialog::getOpenFileName(this, QStringLiteral("Select Map Decompiler"),
		_programEdit->text(),
		QStringLiteral("Map decompiler (MapDecompilerCmdLine.dll MapDecompilerCmdLine.exe);;All Files (*.*)"));

	if (!fileName.isEmpty())
	{
		_programEdit->setText(QDir::toNativeSeparators(fileName));
		UpdateProgramLabel();
	}
}

void OptionsPageMapDecompilerWidget::OnClearProgram()
{
	_programEdit->clear();
	UpdateProgramLabel();
}

void OptionsPageMapDecompilerWidget::OnStrategyChanged()
{
	UpdateTreeOnlyOptionsEnabled();
}

void OptionsPageMapDecompilerWidget::UpdateProgramLabel()
{
	const auto program = FindMapDecompilerProgram(_programEdit->text().trimmed());

	_detectedLabel->setText(program.IsValid()
		? QString{"Found: %1"}.arg(QDir::toNativeSeparators(program.GetDisplayName()))
		: QStringLiteral("Not found - decompiling will not be available."));
}

void OptionsPageMapDecompilerWidget::UpdateTreeOnlyOptionsEnabled()
{
	const bool isTree = static_cast<MapDecompilerStrategy>(_strategyCombo->currentData().toInt())
		== MapDecompilerStrategy::Tree;

	_applyNullCheck->setEnabled(isTree);
	_originBrushesCheck->setEnabled(isTree);
	_mergeBrushesCheck->setEnabled(isTree);
	_includeLiquidsCheck->setEnabled(isTree);
	_brushOptimizationCombo->setEnabled(isTree);
}
